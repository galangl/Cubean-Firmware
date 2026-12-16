#include "app.hpp"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_gap_ble_api.h"
#include "esp_gatts_api.h"
#include "esp_gatt_common_api.h"
#include <mutex>
#include "freertos/task.h"
namespace rsp {void init();void gap(esp_gap_ble_cb_event_t,esp_ble_gap_cb_param_t*);}
static esp_bd_addr_t hibeanPeer{};
static esp_gatt_if_t iface=ESP_GATT_IF_NONE;
static uint16_t conn=0,service=0,rxHandle=0,txHandle=0,cccd=0,mtu=23;
static bool connected=false,subscribed=false;
static std::mutex bleMutex;
static int lastOutputs=-1;
static uint8_t serviceUuid[16]={0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e};
static uint8_t rxUuid[16]={0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e};
static uint8_t txUuid[16]={0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e};
static esp_ble_adv_params_t adv{};
static uint8_t advDone=0;
static void gap(esp_gap_ble_cb_event_t e,esp_ble_gap_cb_param_t *p){
 rsp::gap(e,p);
 if(e==ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT&&p->adv_data_cmpl.status==ESP_BT_STATUS_SUCCESS)advDone|=1;
 if(e==ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT&&p->scan_rsp_data_cmpl.status==ESP_BT_STATUS_SUCCESS)advDone|=2;
 if(advDone==3&&(e==ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT||e==ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT))esp_ble_gap_start_advertising(&adv);
}
static void gatts(esp_gatts_cb_event_t e,esp_gatt_if_t g,esp_ble_gatts_cb_param_t *p){
 if(e==ESP_GATTS_REG_EVT){
  iface=g;esp_ble_gap_set_device_name("CUBEAN_ESP32");
  esp_gatt_srvc_id_t id{};id.is_primary=true;id.id.uuid.len=ESP_UUID_LEN_128;memcpy(id.id.uuid.uuid.uuid128,serviceUuid,16);
  ESP_ERROR_CHECK(esp_ble_gatts_create_service(g,&id,8));
 }else if(e==ESP_GATTS_CREATE_EVT){
  service=p->create.service_handle;esp_bt_uuid_t u{};u.len=ESP_UUID_LEN_128;memcpy(u.uuid.uuid128,rxUuid,16);
  ESP_ERROR_CHECK(esp_ble_gatts_add_char(service,&u,ESP_GATT_PERM_WRITE,ESP_GATT_CHAR_PROP_BIT_WRITE|ESP_GATT_CHAR_PROP_BIT_WRITE_NR,nullptr,nullptr));
 }else if(e==ESP_GATTS_ADD_CHAR_EVT){
  if(memcmp(p->add_char.char_uuid.uuid.uuid128,rxUuid,16)==0){
   rxHandle=p->add_char.attr_handle;esp_bt_uuid_t u{};u.len=ESP_UUID_LEN_128;memcpy(u.uuid.uuid128,txUuid,16);
   ESP_ERROR_CHECK(esp_ble_gatts_add_char(service,&u,ESP_GATT_PERM_READ,ESP_GATT_CHAR_PROP_BIT_NOTIFY|ESP_GATT_CHAR_PROP_BIT_READ,nullptr,nullptr));
  }else {
   txHandle=p->add_char.attr_handle;esp_bt_uuid_t u{};u.len=ESP_UUID_LEN_16;u.uuid.uuid16=ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
   ESP_ERROR_CHECK(esp_ble_gatts_add_char_descr(service,&u,ESP_GATT_PERM_READ|ESP_GATT_PERM_WRITE,nullptr,nullptr));
  }
 }else if(e==ESP_GATTS_ADD_CHAR_DESCR_EVT){
  cccd=p->add_char_descr.attr_handle;ESP_ERROR_CHECK(esp_ble_gatts_start_service(service));
  esp_ble_adv_data_t data{};data.flag=ESP_BLE_ADV_FLAG_GEN_DISC|ESP_BLE_ADV_FLAG_BREDR_NOT_SPT;
  data.service_uuid_len=16;data.p_service_uuid=serviceUuid;ESP_ERROR_CHECK(esp_ble_gap_config_adv_data(&data));
  esp_ble_adv_data_t scan{};scan.set_scan_rsp=true;scan.include_name=true;ESP_ERROR_CHECK(esp_ble_gap_config_adv_data(&scan));
 }else if(e==ESP_GATTS_CONNECT_EVT){
  // Bluedroid also announces our outgoing central link to the GATT server.
  if(p->connect.link_role!=1)return;
  std::lock_guard<std::mutex> guard(bleMutex);
  memcpy(hibeanPeer,p->connect.remote_bda,6);connected=true;subscribed=false;lastOutputs=-1;conn=p->connect.conn_id;mtu=23;
 }else if(e==ESP_GATTS_DISCONNECT_EVT){
  {std::lock_guard<std::mutex> guard(bleMutex);
   if(!connected||conn!=p->disconnect.conn_id||memcmp(hibeanPeer,p->disconnect.remote_bda,6))return;
   connected=false;subscribed=false;}
  ble_disconnected();esp_ble_gap_start_advertising(&adv);
 }else if(e==ESP_GATTS_MTU_EVT){std::lock_guard<std::mutex> guard(bleMutex);if(connected&&p->mtu.conn_id==conn)mtu=p->mtu.mtu;
 }else if(e==ESP_GATTS_WRITE_EVT){
  auto &w=p->write;
  {std::lock_guard<std::mutex> guard(bleMutex);if(!connected||conn!=w.conn_id||memcmp(hibeanPeer,w.bda,6))return;}
  if(w.is_prep||w.offset||w.len>127){
   if(w.need_rsp)esp_ble_gatts_send_response(g,w.conn_id,w.trans_id,ESP_GATT_INVALID_ATTR_LEN,nullptr);
   return;
  }
  if(w.need_rsp)esp_ble_gatts_send_response(g,w.conn_id,w.trans_id,ESP_GATT_OK,nullptr);
  if(w.handle==cccd&&w.len==2){std::lock_guard<std::mutex> guard(bleMutex);subscribed=(w.value[0]&1)!=0;lastOutputs=-1;}
  if(w.handle==rxHandle){
   // HiBean NUS sends a complete command per write; also accept multiple newline-delimited commands.
   cubean::Lines lines;lines.feed(w.value,w.len,[](const std::string &s){app_command(s,cubean::Source::Ble);});
   if(!lines.pending.empty()&&!lines.overflow)app_command(lines.pending,cubean::Source::Ble);
  }
 }else if(e==ESP_GATTS_READ_EVT){
  esp_gatt_rsp_t r{};r.attr_value.handle=p->read.handle;
  auto status=ESP_GATT_OK;
  {std::lock_guard<std::mutex> guard(bleMutex);
   if(!connected||conn!=p->read.conn_id)return;
   if(p->read.handle==cccd){r.attr_value.len=2;r.attr_value.value[0]=subscribed?1:0;}
   else if(p->read.handle==txHandle){
    xSemaphoreTake(coreMutex,portMAX_DELAY);
    auto data=core.tc4Status(cubean::Source::Ble,app_now());
    xSemaphoreGive(coreMutex);
    r.attr_value.len=data.size();memcpy(r.attr_value.value,data.data(),data.size());
   }else status=ESP_GATT_INVALID_HANDLE;
   const auto off=p->read.offset;
   if(off>r.attr_value.len)status=ESP_GATT_INVALID_OFFSET;
   else{
    r.attr_value.offset=off;
    r.attr_value.len=std::min<unsigned>(r.attr_value.len-off,mtu-1);
    memmove(r.attr_value.value,r.attr_value.value+off,r.attr_value.len);
   }
  }
  esp_ble_gatts_send_response(g,p->read.conn_id,p->read.trans_id,status,&r);
 }
}
// Keep a complete TC4 line together, including on a 23-byte MTU.
static bool sendLocked(const std::string &s){
 if(!connected||!subscribed)return false;
 for(size_t pos=0;pos<s.size();){
  size_t n=std::min(s.size()-pos,size_t(mtu-3));
  if(esp_ble_gatts_send_indicate(iface,conn,txHandle,n,(uint8_t*)s.data()+pos,false)!=ESP_OK)return false;
  pos+=n;
 }
 return true;
}
void ble_reply(const std::string &s){
 std::lock_guard<std::mutex> guard(bleMutex);
 sendLocked(s);
}
// Report the same applied percentages as READ, never an actuator command.
// No Bluetooth I/O under coreMutex and no watchdog refresh from outgoing data.
void publishOutputs(){
 std::lock_guard<std::mutex> guard(bleMutex);
 if(!connected||!subscribed||xSemaphoreTake(coreMutex,0)!=pdTRUE)return;
 if(core.owner!=cubean::Source::Ble||!core.blePush){lastOutputs=-1;xSemaphoreGive(coreMutex);return;}
 const int outputs=(core.heat<<8)|core.fan;
 std::string line;
 if(outputs!=lastOutputs)line=core.tc4Status(cubean::Source::Ble,app_now());
 xSemaphoreGive(coreMutex);
 if(!line.empty()&&sendLocked(line))lastOutputs=outputs;
}
void ble_start(){
 adv.adv_int_min=0x40;adv.adv_int_max=0x80;adv.adv_type=ADV_TYPE_IND;
 adv.own_addr_type=BLE_ADDR_TYPE_PUBLIC;adv.channel_map=ADV_CHNL_ALL;adv.adv_filter_policy=ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
 // Espressif C macro omits zero-valued members in its C++ aggregate.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
 esp_bt_controller_config_t config=BT_CONTROLLER_INIT_CONFIG_DEFAULT();
#pragma GCC diagnostic pop
 ESP_ERROR_CHECK(esp_bt_controller_init(&config));
 ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
 ESP_ERROR_CHECK(esp_bluedroid_init());ESP_ERROR_CHECK(esp_bluedroid_enable());
 ESP_ERROR_CHECK(esp_ble_gap_register_callback(gap));ESP_ERROR_CHECK(esp_ble_gatts_register_callback(gatts));
 ESP_ERROR_CHECK(esp_ble_gatt_set_local_mtu(158));ESP_ERROR_CHECK(esp_ble_gatts_app_register(0));
 rsp::init();
}
