"""Run the production RoastSense client with a deterministic BLE host.
This exercises the state machine, not a Bluetooth radio or physical meter."""
from pathlib import Path
import tempfile
import subprocess
import re
root=Path(__file__).resolve().parents[1]
src=(root/'main/roastsense.cpp').read_text()
src=re.sub(r'^#include "(?!roastsense.hpp).+"$', '',src,flags=re.M)
stubs=r'''
#include "roastsense.hpp"
void publishOutputs(){}
#include <cassert>
#include "core.hpp"
#include <algorithm>
#include <array>
#include <vector>
using esp_bd_addr_t=uint8_t[6];
using esp_ble_addr_type_t=int;
using esp_gatt_if_t=int;
using esp_gattc_cb_event_t=int;
using esp_gap_ble_cb_event_t=int;
enum {
 ESP_OK=0,ESP_GATT_OK=0,ESP_BT_STATUS_SUCCESS=0,pdPASS=1,ESP_GATT_CHAR_PROP_BIT_NOTIFY=1,
 ESP_GATT_CHAR_PROP_BIT_WRITE=2, ESP_GATT_IF_NONE=255,ESP_UUID_LEN_16=2,ESP_UUID_LEN_128=16,
 ESP_GATTC_REG_EVT,ESP_GATTC_OPEN_EVT,ESP_GATTC_CLOSE_EVT,ESP_GATTC_DISCONNECT_EVT,ESP_GATTC_DIS_SRVC_CMPL_EVT,
 ESP_GATTC_SEARCH_RES_EVT,ESP_GATTC_SEARCH_CMPL_EVT,ESP_GATTC_REG_FOR_NOTIFY_EVT,
 ESP_GATTC_WRITE_DESCR_EVT, ESP_GATTC_WRITE_CHAR_EVT,ESP_GATTC_NOTIFY_EVT,
 ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT,ESP_GAP_BLE_SCAN_START_COMPLETE_EVT,
 ESP_GAP_BLE_SCAN_RESULT_EVT,ESP_GAP_SEARCH_INQ_CMPL_EVT,ESP_GAP_SEARCH_INQ_RES_EVT,
 ESP_GATT_WRITE_TYPE_RSP,ESP_GATT_AUTH_REQ_NONE,ESP_GATT_UUID_CHAR_CLIENT_CONFIG,
 BLE_SCAN_TYPE_ACTIVE, BLE_ADDR_TYPE_PUBLIC, BLE_SCAN_FILTER_ALLOW_ALL, BLE_SCAN_DUPLICATE_DISABLE
};
struct esp_bt_uuid_t{int len;struct{uint8_t uuid128[16];int uuid16;}uuid;};
struct Event{
 int app_id=42,status=0,search_evt=0,ble_addr_type=0,count=0;
 uint16_t conn_id=3,handle=10,start_handle=2,end_handle=30,value_len=0;
 uint8_t remote_bda[6]={1,2,3,4,5,6},bda[6]={1,2,3,4,5,6},ble_adv[31]={4,9,'R','S','P'},adv_data_len=5,scan_rsp_len=0;
 uint8_t*value=nullptr;struct{esp_bt_uuid_t uuid;}srvc_id{};
};
struct esp_ble_gattc_cb_param_t{
 Event reg,open,close,disconnect,dis_srvc_cmpl,search_res,search_cmpl,reg_for_notify,write,notify;
};
struct esp_ble_gap_cb_param_t{Event scan_param_cmpl,scan_start_cmpl,scan_rst;};
struct esp_ble_scan_params_t{int scan_type,own_addr_type,scan_filter_policy,scan_interval,scan_window,scan_duplicate;};
struct esp_gattc_char_elem_t{uint16_t char_handle=10;int properties=3;};
struct esp_gattc_descr_elem_t{uint16_t handle=11;};
uint64_t tick=1000;
uint64_t app_now(){return tick;}
int xTaskCreate(...){return pdPASS;}
void vTaskDelay(...){}
int pdMS_TO_TICKS(int n){return n;}
int esp_ble_gattc_unregister_for_notify(...){return ESP_OK;}
int esp_ble_gattc_register_for_notify(...){return ESP_OK;}
int closed=0,cancelled=0,opened=0,scans=0,commits=0,scanSeconds=0;
std::array<uint8_t,6> requested{};
struct esp_ble_gattc_cancel_open_params_t{int gattc_if;esp_bd_addr_t remote_bda;};
int esp_ble_gattc_cancel_open(esp_ble_gattc_cancel_open_params_t*p){assert(p->gattc_if==6);++cancelled;return ESP_OK;}
int esp_ble_gattc_close(int id,int){assert(id==6);++closed;return ESP_OK;}
using nvs_handle_t=int;
constexpr int NVS_READONLY=1,NVS_READWRITE=2,ESP_ERR_NVS_NOT_FOUND=0x1102;
std::vector<uint8_t> flash;
bool storageFailure=false;
int nvs_open(const char* name,int mode,int*n){
 assert(!strcmp(name,"cubean"));*n=mode;return storageFailure?-1:ESP_OK;
}
void nvs_close(int){}
int nvs_get_blob(int n,const char*k,void*dest,size_t*s){
 assert(n==NVS_READONLY&&!strcmp(k,"rsp_meter"));
 if(flash.size()>*s||flash.empty())return -1;
 *s=flash.size();memcpy(dest,flash.data(),*s);return ESP_OK;
}
int nvs_set_blob(int n,const char*k,const void*data,size_t s){
 assert(n==NVS_READWRITE&&!strcmp(k,"rsp_meter"));
 auto*d=static_cast<const uint8_t*>(data);flash.assign(d,d+s);return ESP_OK;
}
int nvs_erase_key(int n,const char*k){
 assert(n==NVS_READWRITE&&!strcmp(k,"rsp_meter"));flash.clear();return ESP_OK;
}
int nvs_commit(int){++commits;return ESP_OK;}
int esp_ble_gap_stop_scanning(...){return ESP_OK;}
int esp_ble_gattc_register_callback(...){return ESP_OK;}
int esp_ble_gattc_app_register(...){return ESP_OK;}
int esp_ble_gattc_send_mtu_req(...){return ESP_OK;}
int esp_ble_gattc_search_service(...){return ESP_OK;}
int esp_ble_gattc_get_descr_by_char_handle(...){return ESP_OK;}
int esp_ble_gattc_write_char_descr(...){return ESP_OK;}
int esp_ble_gap_start_scanning(int seconds){++scans;scanSeconds=seconds;return ESP_OK;}
int esp_ble_gap_set_scan_params(...){return ESP_OK;}
int esp_ble_gattc_open(int id,uint8_t*addr,int type,bool direct){
 assert(id==6&&direct&&type==0);memcpy(requested.data(),addr,6);++opened;return ESP_OK;
}
int esp_ble_gattc_get_char_by_uuid(int,int,int,int,esp_bt_uuid_t key,...){
 uint8_t expected[]={0,0,0,0,17,17,17,17,34,34,34,34,51,51,51,51};
 assert(key.len==16&&!memcmp(expected,key.uuid.uuid128,16));return ESP_OK;
}
std::vector<int> sent;
int esp_ble_gattc_write_char(int,int conn,int handle,int n,uint8_t*d,int rsp,int){
 assert(conn==3&&handle==10&&n==10&&rsp==ESP_GATT_WRITE_TYPE_RSP);
 sent.push_back((d[6]<<8)|d[7]);return 0;
}
'''
test=r'''
namespace rsp { Reading fixture[8];Reading*history=fixture; }
int main(){
 using namespace rsp;
 esp_ble_gattc_cb_param_t p;esp_ble_gap_cb_param_t scan;
 auto fire=[&](int e){receive(e,6,&p);};
 auto ready=[](const char* state){assert(!strcmp(view(tick).state,state));};
 init();fire(ESP_GATTC_REG_EVT);
 // Never try to connect from an unverified / corrupt record or while blocked.
 for(auto bad:std::vector<std::vector<uint8_t>>{{1,3,7},{1,4,1,2,3,4,5,6},
       {3,0,1,2,3,4,5,6},{1,0,0,0,0,0,0,0},{1,0,255,255,255,255,255,255}}){
  flash=bad;restoreMeter();assert(!view(tick).remembered);
 }
 flash.clear();
 action(Action::Find);serviceMeter();ready("off");assert(!opened);
 allowPairing(true);
 auto pair=[&](){
  action(Action::Find);gap(ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT,&scan);assert(scanSeconds==5);
  scan.scan_rst.search_evt=ESP_GAP_SEARCH_INQ_RES_EVT;gap(ESP_GAP_BLE_SCAN_RESULT_EVT,&scan);
  scan.scan_rst.search_evt=ESP_GAP_SEARCH_INQ_CMPL_EVT;gap(ESP_GAP_BLE_SCAN_RESULT_EVT,&scan);
  ready("select");action(Action::Link);
 };
 auto verify=[&](){
  fire(ESP_GATTC_OPEN_EVT);fire(ESP_GATTC_DIS_SRVC_CMPL_EVT);
  p.search_res.srvc_id.uuid=uuid(service);fire(ESP_GATTC_SEARCH_RES_EVT);fire(ESP_GATTC_SEARCH_CMPL_EVT);
  fire(ESP_GATTC_REG_FOR_NOTIFY_EVT);p.write.handle=11;fire(ESP_GATTC_WRITE_DESCR_EVT);p.write.handle=10;
  ready("ready");
 };
 auto connected=[&](){pair();verify();};
 // A rejected subscription can never replace a saved address.
 pair();fire(ESP_GATTC_OPEN_EVT);fire(ESP_GATTC_DIS_SRVC_CMPL_EVT);
 p.search_res.srvc_id.uuid=uuid(service);fire(ESP_GATTC_SEARCH_RES_EVT);fire(ESP_GATTC_SEARCH_CMPL_EVT);
 fire(ESP_GATTC_REG_FOR_NOTIFY_EVT);p.write.handle=11;p.write.status=1;fire(ESP_GATTC_WRITE_DESCR_EVT);
 p.write.status=0;p.write.handle=10;ready("lost");saveMeterIfChanged();assert(!view(tick).remembered&&flash.empty()&&!commits);
 connected();assert(view(tick).savePending);
 storageFailure=true;saveMeterIfChanged();assert(!commits&&view(tick).savePending);
 storageFailure=false;tick+=30000;saveMeterIfChanged();saveMeterIfChanged();
 assert(commits==1&&!view(tick).savePending&&flash==std::vector<uint8_t>({1,0,1,2,3,4,5,6}));
 assert(sent.empty());action(Action::Test);serviceMeter();
 fire(ESP_GATTC_WRITE_CHAR_EVT);fire(ESP_GATTC_WRITE_CHAR_EVT);ready("starting");
 uint8_t frame[]={253,250,12,0,4,2,32, 0,10, 4,57, 0,9, 0,1, 0,127, 0,75, 250,253};
 p.notify.value=frame;p.notify.value_len=sizeof frame;fire(ESP_GATTC_NOTIFY_EVT);
 ready("live");action(Action::End);serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);ready("ready");
 assert((sent==std::vector<int>{0x1010,0x1101,0x1102}));
 running(true);serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);fire(ESP_GATTC_WRITE_CHAR_EVT);
 fire(ESP_GATTC_NOTIFY_EVT);assert(sample(tick,1000).ag10==1081);
 tick+=3000;ready("stale");assert(!view(tick).reading.valid());
 fire(ESP_GATTC_NOTIFY_EVT);ready("live");
 p.disconnect.conn_id=9;fire(ESP_GATTC_DISCONNECT_EVT);ready("live");
 running(false);serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);ready("ready");
 assert((sent==std::vector<int>{0x1010,0x1101,0x1102,0x1010,0x1101,0x1102}));
 p.disconnect.conn_id=3;fire(ESP_GATTC_DISCONNECT_EVT);ready("lost");assert(!view(tick).reading.valid());
 // A boot restores only the verified address, not any measurement or test.
 auto last=flash;
 action(Action::Disconnect);ready("off");saveMeterIfChanged();
 assert(flash.empty()&&commits==2&&!view(tick).remembered);
 tick+=90000;serviceMeter();ready("off");flash=last;restoreMeter();ready("lost");
 allowPairing(false);int count=scans;tick+=11000;serviceMeter();assert(scans==count);
 allowPairing(true);serviceMeter();ready("scanning");
 auto scanBegin=[&](){
  gap(ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT,&scan);
  assert(scanSeconds==3&&view(tick).reconnecting);
 };
 auto adv=[&](int address,int type=0){
  scan.scan_rst.bda[0]=address;scan.scan_rst.ble_addr_type=type;
  scan.scan_rst.search_evt=ESP_GAP_SEARCH_INQ_RES_EVT;gap(ESP_GAP_BLE_SCAN_RESULT_EVT,&scan);
 };
 auto done=[&](){
  scan.scan_rst.search_evt=ESP_GAP_SEARCH_INQ_CMPL_EVT;gap(ESP_GAP_BLE_SCAN_RESULT_EVT,&scan);
 };
 int attempts=opened;
 scanBegin();adv(2);adv(1,1);done();ready("lost");assert(opened==attempts);
 auto waitRetry=[&](unsigned seconds){
  assert(view(tick).retrySeconds==seconds);
  tick+=seconds*1000-1;serviceMeter();ready("lost");++tick;serviceMeter();ready("scanning");
  scanBegin();
 };
 for(unsigned s:{3,6,12,24,45,60}){waitRetry(s);adv(2);done();assert(opened==attempts);}
 waitRetry(60);for(int i=3;i<11;i++)adv(i);adv(1);done();
 assert(opened==attempts+1&&requested[0]==1);verify();serviceMeter();ready("ready");
 assert(!view(tick).reading.valid()&&!view(tick).savePending&&!view(tick).testing);
 // Real link loss mid-roast: no replay of old color, no fake CHARGE.
 running(true);serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);fire(ESP_GATTC_WRITE_CHAR_EVT);
 fire(ESP_GATTC_NOTIFY_EVT);ready("live");
 fire(ESP_GATTC_CLOSE_EVT);ready("lost");assert(!sample(tick,0).valid());
 fire(ESP_GATTC_NOTIFY_EVT);assert(!view(tick).reading.valid());
 waitRetry(3);adv(1);done();verify();serviceMeter();
 fire(ESP_GATTC_WRITE_CHAR_EVT);fire(ESP_GATTC_WRITE_CHAR_EVT);ready("starting");
 assert(!sample(tick,0).valid());fire(ESP_GATTC_NOTIFY_EVT);assert(sample(tick,0).ag10==1081);
 tick+=2600;serviceMeter();ready("stale");assert(!sample(tick,0).valid());
 tick+=9400;serviceMeter();ready("lost");assert(view(tick).reconnecting);
 waitRetry(3);adv(1);done();verify();
 // DROP raced a Curve request. Never send Start after the roast ends.
 serviceMeter();assert(sent.back()==0x1010);running(false);fire(ESP_GATTC_WRITE_CHAR_EVT);
 assert(sent.back()==0x1102);fire(ESP_GATTC_WRITE_CHAR_EVT);ready("ready");
 // Connecting manually during HiBean preheat, then in a running roast.
 cubean::Core c;using S=cubean::Source;
 c.temp=156;c.lastRx=tick;c.pidMax=80;
 assert(c.command("PREHEAT;200;80;3",S::Local,tick).empty());c.select(S::Ble,tick);
 c.lastRx=++tick;c.tick(tick);tick+=2000;c.lastRx=tick;c.tick(tick);
 assert(c.pid&&c.preheating&&c.heat>0&&c.meterPairingAllowed(tick)&&!c.networkSetupAllowed(tick));
 auto unchanged=[&](auto f){
  auto before=c.packet(tick);auto revision=c.controlRevision;auto epoch=c.controlEpoch;
  auto session=c.session;auto start=c.started;auto samples=c.count;auto marks=c.events;
  auto lastRemote=c.lastRemote;auto owner=c.owner;auto timer=c.preheatStarted;auto pid=c.pid;
  f();
  assert(c.packet(tick)==before&&c.controlRevision==revision&&c.controlEpoch==epoch&&c.owner==owner);
  assert(c.lastRemote==lastRemote&&session==c.session&&c.started==start&&c.count==samples&&marks==c.events);
  assert(timer==c.preheatStarted&&pid==c.pid);
 };
 unchanged([&](){
  action(Action::Disconnect);ready("off");connected();serviceMeter();ready("ready");
 });
 assert(c.mark(cubean::Charge,tick));running(c.running);
 assert(c.command("OT1;52",S::Ble,tick).empty()&&c.bleHeating);
 tick+=1000;c.lastRx=tick;c.tick(tick);assert(c.count==1);
 unchanged([&](){
  action(Action::Disconnect);connected();
  action(Action::Test);assert(!view(tick).testing);
  serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);fire(ESP_GATTC_WRITE_CHAR_EVT);
  fire(ESP_GATTC_NOTIFY_EVT);ready("live");assert(sample(tick,c.started).valid());
  action(Action::Disconnect);serviceMeter();fire(ESP_GATTC_WRITE_CHAR_EVT);ready("off");
  assert(!view(tick).remembered&&!view(tick).reconnecting);
 });
 assert(c.command("OT2;39",S::Local,tick).empty()&&c.bleHeating);
 assert(c.command("OT1;46",S::Ble,tick).empty()&&c.heat==46);
 // Timeout, cancellation and late events must not re-enable a forgotten peer.
 pair();tick+=18001;serviceMeter();ready("lost");assert(cancelled==1);
 pair();action(Action::Disconnect);ready("off");assert(cancelled==2);
 count=closed;fire(ESP_GATTC_OPEN_EVT);assert(closed==count+1);ready("off");
 c.lastRx=tick;c.tick(tick);assert(c.cooling&&!c.heat&&c.owner==S::Local);
 running(false);connected();fire(ESP_GATTC_DISCONNECT_EVT);waitRetry(3);
 action(Action::Find);adv(1);done();ready("select");action(Action::Link);verify();
 assert(!view(tick).reconnecting);
 fire(ESP_GATTC_DISCONNECT_EVT);action(Action::Disconnect);
 tick+=90000;serviceMeter();ready("off");
 // A failed command after re-pair must not yield stale samples.
 connected();running(true);serviceMeter();tick+=5100;serviceMeter();ready("lost");
 assert(!sample(tick,0).valid());allowPairing(false);tick+=9000;serviceMeter();ready("lost");
 puts("PASS: simulated BLE, saved address, backoff, boot, warm pair, mid-roast join and recovery, stale gap, DROP race, cancel/forget, NVS retry, HiBean manual control and timeout, no output or timeline changes");
}
'''
with tempfile.TemporaryDirectory() as d:
    out=Path(d)/'link'
    subprocess.run(['g++','-no-pie','-fsanitize=address,undefined','-I',str(root/'main'),'-std=c++17','-x','c++','-',str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(out)],
                   input=stubs+src+test, text=True,check=True)
    subprocess.run([str(out)],check=True,timeout=10)
