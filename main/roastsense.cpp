#include "app.hpp"
#include "roastsense.hpp"
#include "nvs.h"
#include "esp_gattc_api.h"
#include "esp_gap_ble_api.h"
#include "freertos/task.h"
#include <atomic>
#include <mutex>

namespace rsp {
namespace {
enum class Stage { Off, Scan, Select, Opening, Services, Search, Register, Subscribe,
                   Ready, Curve, Start, Stream, Stop, Lost };
struct Peer { esp_bd_addr_t addr{}; esp_ble_addr_type_t type{}; };
std::mutex guard;
std::atomic<bool> roast{false},pairingAllowed{false};
// Schema, Bluetooth address type and six address bytes; never serialize a
// platform struct or resume test, roast or control state from flash.
using Identity=std::array<uint8_t,8>;
Identity remembered{},persisted{};
Identity identity(const Peer &p){
 Identity key{1,uint8_t(p.type)};
 memcpy(key.data()+2,p.addr,6);
 return key;
}
bool validIdentity(const Identity &key){
 return key[0]==1&&key[1]<=3&&
        !std::all_of(key.begin()+2,key.end(),[](uint8_t v){return v==0;})&&
        !std::all_of(key.begin()+2,key.end(),[](uint8_t v){return v==255;});
}
bool seeking=false,seen=false;
uint64_t retryAt=0,nextSave=0;
unsigned failures=0;
void retryLater(){
 if(!remembered[0]){retryAt=0;return;}
 constexpr unsigned delays[]={3,6,12,24,45,60};
 retryAt=app_now()+1000ULL*delays[failures];
 if(failures<5)++failures;
}
Stage stage=Stage::Off;
Peer candidates[6],peer;
int found=0,choice=0;
bool test=false,ending=false,worker=false;
const char* reason="Meter off";
uint64_t since=0,deadline=0;
esp_gatt_if_t client=ESP_GATT_IF_NONE;
constexpr uint16_t none=0xffff;
uint16_t link=none,attr=0,cccd=0,first=0,last=0;
uint8_t seq=0;
Capture capture;
Parser parser;
esp_bt_uuid_t uuid(const uint8_t* value){
 esp_bt_uuid_t id{};id.len=ESP_UUID_LEN_128;memcpy(id.uuid.uuid128,value,16);return id;
}
void enter(Stage next,unsigned timeout=0){
 stage=next;since=app_now();deadline=timeout?since+timeout:0;
}
void finish(const char* problem=nullptr){
 auto prev=stage;enter(problem?Stage::Lost:Stage::Off);
 reason=problem?problem:"Meter off";
 if(prev==Stage::Scan)esp_ble_gap_stop_scanning();
 if(prev==Stage::Opening){
  esp_ble_gattc_cancel_open_params_t cancel{};
  cancel.gattc_if=client;memcpy(cancel.remote_bda,peer.addr,6);
  esp_ble_gattc_cancel_open(&cancel);
 }
 if(link!=none){
  if(attr)esp_ble_gattc_unregister_for_notify(client,peer.addr,attr);
  esp_ble_gattc_close(client,link);
 }
 link=none;attr=cccd=first=last=0;test=ending=false;
 capture={};parser.n=0;seeking=seen=false;
 if(problem)retryLater();else retryAt=0;
}
void startSearch(bool automatic){
 if(client==ESP_GATT_IF_NONE||!worker||!history){finish("Meter unavailable. Restart while idle.");return;}
 found=choice=0;seeking=automatic;seen=false;retryAt=0;
 enter(Stage::Scan,9000);
 // Short, low-duty background scans leave time for HiBean and Wi-Fi.
 static esp_ble_scan_params_t scan{};
 scan.scan_type=BLE_SCAN_TYPE_ACTIVE;scan.own_addr_type=BLE_ADDR_TYPE_PUBLIC;
 scan.scan_filter_policy=BLE_SCAN_FILTER_ALLOW_ALL;scan.scan_interval=160;
 scan.scan_window=automatic?24:40;scan.scan_duplicate=BLE_SCAN_DUPLICATE_DISABLE;
 if(esp_ble_gap_set_scan_params(&scan)!=ESP_OK)finish("Bluetooth scan failed. Retry.");
}
void openMeter(const Peer &target){
 if(!pairingAllowed.load()){finish("Meter pairing paused.");return;}
 peer=target;seq=0;enter(Stage::Opening,18000);
 if(esp_ble_gattc_open(client,peer.addr,peer.type,true)!=ESP_OK)finish("Cannot open meter. Try again.");
}
void send(Command cmd){
 enter(cmd==Command::Curve?Stage::Curve:cmd==Command::Start?Stage::Start:Stage::Stop,4000);
 auto frame=request(cmd,++seq);
 if(esp_ble_gattc_write_char(client,link,attr,frame.size(),frame.data(),
      ESP_GATT_WRITE_TYPE_RSP,ESP_GATT_AUTH_REQ_NONE)!=ESP_OK)finish("Meter write failed. Reconnect.");
}
// No control lock or roaster command in the client. Meter activity never
// renews a heat watchdog or changes the selected controller.
void serviceMeter(){
  std::lock_guard<std::mutex> l(guard);
  const auto now=app_now();
  if(stage>=Stage::Scan&&stage<=Stage::Subscribe&&!pairingAllowed.load()){
   finish("Meter pairing paused.");return;
  }
  if(deadline&&now>=deadline){finish("Meter timeout. Check other apps.");return;}
  if(retryAt&&now>=retryAt&&stage==Stage::Lost&&pairingAllowed.load()&&worker&&history&&client!=ESP_GATT_IF_NONE){
   startSearch(true);return;
  }
  bool active=roast.load();
  if(active&&test){
   // A live check may still be streaming when CHARGE is pressed. Do not
   // include a pre-charge crack peak in the new roast.
   capture={};parser.n=0;test=false;
  }
  if(stage==Stage::Ready&&(active||test)){
   capture={};parser.n=0;send(Command::Curve);
  }else if(stage==Stage::Stream&&((!active&&!test)||ending)){
   capture={};parser.n=0;send(Command::Stop);
  }else if(stage==Stage::Stream&&active&&now-(capture.received?capture.received:since)>=12000){
   // The ACL can stay up after the meter stops sending measurements.
   finish("No meter readings. Retrying.");
  }
}
void meterTask(void*){
 for(;;){
  vTaskDelay(pdMS_TO_TICKS(150));
  serviceMeter();
  // Same radio cadence; serviceMeter has released its own lock here.
  publishOutputs();
 }
}
void receive(esp_gattc_cb_event_t e,esp_gatt_if_t id,esp_ble_gattc_cb_param_t*p){
 std::lock_guard<std::mutex> l(guard);
 if(e==ESP_GATTC_REG_EVT){
  if(p->reg.app_id==42&&p->reg.status==ESP_GATT_OK)client=id;
  return;
 }
 if(client==ESP_GATT_IF_NONE||(id!=client&&id!=ESP_GATT_IF_NONE))return;
 if(e==ESP_GATTC_OPEN_EVT){
  if(stage!=Stage::Opening||memcmp(p->open.remote_bda,peer.addr,6)){
   if(p->open.status==ESP_GATT_OK&&p->open.conn_id!=link&&id==client)esp_ble_gattc_close(client,p->open.conn_id);
   return;
  }
  if(p->open.status!=ESP_GATT_OK){
   enter(Stage::Lost);finish("Cannot connect. Close other meter apps.");return;
  }
  link=p->open.conn_id;enter(Stage::Services,15000);
  esp_ble_gattc_send_mtu_req(client,link); // Split notifications are valid too.
  return;
 }
 if(link==none)return;
 if((e==ESP_GATTC_DISCONNECT_EVT&&p->disconnect.conn_id==link&&!memcmp(p->disconnect.remote_bda,peer.addr,6))||
    (e==ESP_GATTC_CLOSE_EVT&&p->close.conn_id==link&&!memcmp(p->close.remote_bda,peer.addr,6))){
  if(attr)esp_ble_gattc_unregister_for_notify(client,peer.addr,attr);
  link=none;finish("Meter disconnected.");return;
 }
 switch(e){
 case ESP_GATTC_DIS_SRVC_CMPL_EVT:{
  if(stage!=Stage::Services||p->dis_srvc_cmpl.conn_id!=link)return;
  enter(Stage::Search,7000);auto target=uuid(service);
  if(p->dis_srvc_cmpl.status!=ESP_GATT_OK||esp_ble_gattc_search_service(client,link,&target)!=ESP_OK)
   finish("Meter service discovery failed.");
  break;
 }
 case ESP_GATTC_SEARCH_RES_EVT:{
  auto&r=p->search_res;
  if(stage==Stage::Search&&r.conn_id==link&&r.srvc_id.uuid.len==16&&!memcmp(r.srvc_id.uuid.uuid.uuid128,service,16)){
   first=r.start_handle;last=r.end_handle;
  }
  break;
 }
 case ESP_GATTC_SEARCH_CMPL_EVT:{
  if(stage!=Stage::Search||p->search_cmpl.conn_id!=link)return;
  esp_gattc_char_elem_t c{};uint16_t count=1;
  if(p->search_cmpl.status!=ESP_GATT_OK||!first||
      esp_ble_gattc_get_char_by_uuid(client,link,first,last,uuid(io),&c,&count)!=ESP_GATT_OK||count!=1||
      !(c.properties&ESP_GATT_CHAR_PROP_BIT_NOTIFY)||!(c.properties&ESP_GATT_CHAR_PROP_BIT_WRITE)){
   finish("No compatible COFFLOL service. Check model.");return;
  }
  attr=c.char_handle;enter(Stage::Register,5000);
  if(esp_ble_gattc_register_for_notify(client,peer.addr,attr)!=ESP_OK)finish("Meter notifications unavailable.");
  break;
 }
 case ESP_GATTC_REG_FOR_NOTIFY_EVT:{
  if(stage!=Stage::Register||p->reg_for_notify.handle!=attr)return;
  esp_bt_uuid_t key{};key.len=ESP_UUID_LEN_16;key.uuid.uuid16=ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
  esp_gattc_descr_elem_t desc{};uint16_t count=1;
  if(p->reg_for_notify.status!=ESP_GATT_OK||
    esp_ble_gattc_get_descr_by_char_handle(client,link,attr,key,&desc,&count)!=ESP_GATT_OK||count!=1){
   finish("Meter does not support notifications.");return;
  }
  cccd=desc.handle;uint8_t enable[]={1,0};enter(Stage::Subscribe,5000);
  if(esp_ble_gattc_write_char_descr(client,link,cccd,sizeof enable,enable,ESP_GATT_WRITE_TYPE_RSP,ESP_GATT_AUTH_REQ_NONE)!=ESP_OK)
   finish("Could not subscribe to meter.");
  break;
 }
 case ESP_GATTC_WRITE_DESCR_EVT:
  if(stage!=Stage::Subscribe||p->write.conn_id!=link||p->write.handle!=cccd)return;
  if(p->write.status!=ESP_GATT_OK)finish("Meter subscription failed.");
  else{
   // Never remember a scan hit or an unverified connection. The service,
   // characteristic, properties and notification subscription must all pass.
   if(!pairingAllowed.load()){finish("Meter pairing paused.");return;}
   const auto verified=identity(peer);
   if(!validIdentity(verified)){finish("Invalid meter address.");return;}
   remembered=verified;seeking=false;retryAt=0;failures=0;enter(Stage::Ready);
  }
  break;
 case ESP_GATTC_WRITE_CHAR_EVT:
  if(p->write.conn_id!=link||p->write.handle!=attr)return;
  if(p->write.status!=ESP_GATT_OK){finish("Meter command failed. Reconnect.");return;}
  if(stage==Stage::Curve||stage==Stage::Start){
   if(ending||(!roast.load()&&!test))send(Command::Stop);
   else if(stage==Stage::Curve)send(Command::Start);
   else enter(Stage::Stream);
  }
  else if(stage==Stage::Stop){
   if(ending)finish();else enter(Stage::Ready);
  }
  break;
 case ESP_GATTC_NOTIFY_EVT:{
  const auto& n=p->notify;
  if((stage==Stage::Stream||stage==Stage::Start)&&n.conn_id==link&&n.handle==attr&&!memcmp(n.remote_bda,peer.addr,6))
   parser.feed(n.value,n.value_len,[](Reading r){capture.accept(r,app_now());});
  break;
 }
 default:break;
 }
}
}
// Called before tasks start. Wait for the radio, Wi-Fi and initial OTA
// checks to settle before searching. A failed read leaves manual Find usable.
void restoreMeter(){
 nvs_handle_t n;
 if(nvs_open("cubean",NVS_READONLY,&n)!=ESP_OK)return;
 Identity key{};size_t size=key.size();
 const bool ok=nvs_get_blob(n,"rsp_meter",key.data(),&size)==ESP_OK;
 nvs_close(n);
 if(ok&&size==key.size()&&validIdentity(key)){
  remembered=persisted=key;
  enter(Stage::Lost);reason="Waiting for saved meter.";retryAt=app_now()+10000;
 }
}
// Only the storage task writes NVS. Never hold a BLE or control lock
// during flash access. A newer selection remains dirty for the next pass.
void saveMeterIfChanged(){
 Identity key;
 {
  std::lock_guard<std::mutex> l(guard);
  if(remembered==persisted||app_now()<nextSave)return;
  key=remembered;
 }
 nvs_handle_t n;
 bool ok=false;
 if(nvs_open("cubean",NVS_READWRITE,&n)==ESP_OK){
  auto err=key[0]?nvs_set_blob(n,"rsp_meter",key.data(),key.size()):nvs_erase_key(n,"rsp_meter");
  ok=(err==ESP_OK||(!key[0]&&err==ESP_ERR_NVS_NOT_FOUND))&&nvs_commit(n)==ESP_OK;
  nvs_close(n);
 }
 std::lock_guard<std::mutex> l(guard);
 if(ok){persisted=key;nextSave=0;}
 else nextSave=app_now()+30000;
}
void init(){
 if(esp_ble_gattc_register_callback(receive)!=ESP_OK||esp_ble_gattc_app_register(42)!=ESP_OK)return;
 worker=xTaskCreate(meterTask,"meter",4096,nullptr,2,nullptr)==pdPASS;
}
void gap(esp_gap_ble_cb_event_t e,esp_ble_gap_cb_param_t*p){
 std::lock_guard<std::mutex> l(guard);
 if(stage!=Stage::Scan)return;
 if(e==ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT){
  if(p->scan_param_cmpl.status!=ESP_BT_STATUS_SUCCESS||esp_ble_gap_start_scanning(seeking?3:5)!=ESP_OK)finish("Cannot start meter search.");
 }else if(e==ESP_GAP_BLE_SCAN_START_COMPLETE_EVT&&p->scan_start_cmpl.status!=ESP_BT_STATUS_SUCCESS){
  finish("Bluetooth busy. Retry.");
 }else if(e==ESP_GAP_BLE_SCAN_RESULT_EVT){
  const auto&r=p->scan_rst;
  if(r.search_evt==ESP_GAP_SEARCH_INQ_CMPL_EVT){
   if(seeking){
    if(seen)openMeter(peer);
    else finish("Saved meter not found. Check power and other apps.");
   }else if(found)enter(Stage::Select);
   else finish("Not found. Wake the meter and close other apps.");
  }else if(r.search_evt==ESP_GAP_SEARCH_INQ_RES_EVT&&
        r.adv_data_len<=sizeof r.ble_adv&&
        size_t(r.adv_data_len)+r.scan_rsp_len<=sizeof r.ble_adv&&
        (advertised(r.ble_adv,r.adv_data_len)||advertised(r.ble_adv+r.adv_data_len,r.scan_rsp_len))){
   Peer candidate{};memcpy(candidate.addr,r.bda,6);candidate.type=r.ble_addr_type;
   const auto key=identity(candidate);
   if(!validIdentity(key))return;
   // Background discovery matches by address AND type, not name or signal
   // strength. Look past a full list of unrelated peers.
   if(seeking&&key==remembered){peer=candidate;seen=true;}
   for(int i=0;i<found;i++)if(identity(candidates[i])==key)return;
   if(found<6)candidates[found++]=candidate;
  }
 }
}
void action(Action a){
 std::lock_guard<std::mutex> l(guard);
 if(a!=Action::Disconnect&&a!=Action::End&&!pairingAllowed.load())return;
 if(a==Action::Find&&(stage==Stage::Lost||stage==Stage::Off||stage==Stage::Select)){
  startSearch(false);
 }else if(a==Action::Find&&stage==Stage::Scan&&seeking){
  // A deliberate Find takes priority; do not auto-connect after it.
  seeking=false;
 }else if(a==Action::Next&&stage==Stage::Select&&found)choice=(choice+1)%found;
 else if(a==Action::Link&&stage==Stage::Select&&choice<found)openMeter(candidates[choice]);
 else if(a==Action::Test&&stage==Stage::Ready&&!roast.load())test=true;
 else if(a==Action::End&&!roast.load())test=false;
 else if(a==Action::Disconnect){
  // Explicit disconnect means release to other apps, even across a reboot.
  remembered={};retryAt=0;failures=0;seeking=false;test=false;
  if(stage==Stage::Stream||stage==Stage::Stop||stage==Stage::Curve||stage==Stage::Start)ending=true;
  else finish();
 }
}
View view(uint64_t now){
 std::lock_guard<std::mutex> l(guard);
 View v;
 v.canFind=stage==Stage::Lost||stage==Stage::Off||stage==Stage::Select;
 v.canLink=stage==Stage::Select;v.canTest=stage==Stage::Ready;
 v.remembered=remembered[0]!=0;
 v.reconnecting=seeking||retryAt;
 v.savePending=remembered!=persisted;
 if(retryAt>now)v.retrySeconds=unsigned((retryAt-now+999)/1000);
 v.canDisconnect=stage!=Stage::Off&&!ending;v.testing=test;
 if(stage==Stage::Scan&&seeking)v.canFind=true;
 if(v.canLink||link!=none){
  auto& a=v.canLink?candidates[choice].addr:peer.addr;
  snprintf(v.device,sizeof v.device,"%02X:%02X:%02X:%02X:%02X:%02X",a[0],a[1],a[2],a[3],a[4],a[5]);
 }
 if(v.canLink)v.choices=found;
 switch(stage){
 case Stage::Off:break;
 case Stage::Lost:v.state="lost";v.message=reason;break;
 case Stage::Scan:v.state="scanning";v.message=seeking?"Looking for your saved meter...":"Looking for meters...";break;
 case Stage::Select:v.state="select";v.message="Select your meter by Bluetooth address.";break;
 case Stage::Ready:v.state="ready";v.message=roast.load()?"Connected. Starting color measurements...":"Connected. Recording starts at CHARGE.";break;
 case Stage::Curve:case Stage::Start:v.state="starting";v.message="Starting color measurements...";break;
 case Stage::Stream:
  v.reading=capture.live(now);
  if(v.reading.valid()){v.state="live";v.message=test?"Live check - no roast started":"Recording with the roast";}
  else if(capture.received||now>since+5000){v.state="stale";v.message="No fresh data. Check meter and Bluetooth.";}
  else {v.state="starting";v.message="Waiting for the first reading...";}
  break;
 case Stage::Stop:v.state="stopping";v.message="Stopping meter...";break;
 default:v.state="connecting";v.message="Checking COFFLOL service...";break;
 }
 return v;
}
void allowPairing(bool allowed){pairingAllowed.store(allowed);}
void running(bool on){roast.store(on);}
Reading sample(uint64_t now,uint64_t start){
 // Never wait on Bluetooth in the high priority UART/control task.
 std::unique_lock<std::mutex> l(guard,std::try_to_lock);
 if(!l||stage!=Stage::Stream||now<capture.received)return {};
 return capture.take(now,start);
}
} // namespace rsp
