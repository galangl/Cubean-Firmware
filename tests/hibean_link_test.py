"""Exercise the actual GATT I/O, app_command and logger with host BLE/queue shims."""
from pathlib import Path
import subprocess, tempfile, os
root=Path(__file__).resolve().parents[1]
ble=(root/'main/ble.cpp').read_text()
rt=(root/'main/runtime.cpp').read_text()
shim=r'''
#include "roast_file.hpp"
#include <cassert>
#include <vector>
#include <mutex>
using namespace cubean;
Core core;uint64_t now=1000;
uint64_t app_now(){return now;}
bool held=false,sdFailed=false;
const int coreMutex=0,portMAX_DELAY=100,pdTRUE=1,logQueue=1,UART_NUM_0=0,themeId=3;
bool xSemaphoreTake(int,int){assert(!held);return held=true;}
void xSemaphoreGive(int){assert(held);held=false;}
std::vector<LogRow> rows;
int xQueueSend(int,const LogRow*r,int){rows.push_back(*r);return 1;}
void app_save_settings(){}void app_sound(int){}
void diagnostics_sample(Core&){}
bool diagnostics_control(const std::string&, Source, int){return false;}
void uart_write_bytes(int,const char*,size_t){}
namespace rsp{Reading* history=nullptr;void running(bool){}}
std::string app_command(const std::string&,Source,uint32_t=0,uint32_t=0);
void ble_reply(const std::string&);
''' +rt[rt.index("static LogRow capture_row"):rt.index("static QueueHandle_t rxEvents")]+r'''
using esp_bd_addr_t=uint8_t[6];using esp_gatt_if_t=int;
enum{ESP_GATT_IF_NONE,ESP_GATTS_CONNECT_EVT,ESP_GATTS_DISCONNECT_EVT,ESP_GATTS_MTU_EVT,
 ESP_GATTS_WRITE_EVT,ESP_GATTS_READ_EVT,ESP_GATT_INVALID_ATTR_LEN,ESP_GATT_OK,
 ESP_GATT_INVALID_OFFSET,ESP_GATT_INVALID_HANDLE,ESP_OK};
struct P {
 struct{int link_role=1,conn_id=4;esp_bd_addr_t remote_bda{};}connect,disconnect;
 struct{int conn_id=4,mtu=23;}mtu;
 struct{int conn_id=4;esp_bd_addr_t bda{};bool is_prep=false,need_rsp=true;
  int offset=0,len=0,trans_id=1,handle=10;uint8_t value[160]{};}write,read;
};
struct esp_gatt_rsp_t{struct{int handle,len,offset;uint8_t value[512];}attr_value;};
int adv;void esp_ble_gap_start_advertising(int*){}
std::string notified,readBack;int chunks=0;
int esp_ble_gatts_send_indicate(int,int id,int tx,int n,uint8_t*v,bool confirm){
 assert(!held&&id==4&&tx==11&&n<=20&&!confirm);notified.append((char*)v,n);++chunks;return ESP_OK;
}
void esp_ble_gatts_send_response(int,int,int,int status,esp_gatt_rsp_t*r){
 assert(status==ESP_GATT_OK);if(r)readBack.assign((char*)r->attr_value.value,r->attr_value.len);
}
'''+ble[ble.index('static esp_bd_addr_t hibeanPeer'):ble.index('static uint8_t serviceUuid')]+r'''
void event(int e,P*p){
 int g=0;
 if(false){
'''+ble[ble.index(' }else if(e==ESP_GATTS_CONNECT_EVT)'):ble.index('void ble_start()')]+r'''
void rx(std::string s,int handle=10){
 P p;p.write.len=s.size();memcpy(p.write.value,s.data(),s.size());p.write.handle=handle;
 event(ESP_GATTS_WRITE_EVT,&p);
}
int main(){
 rxHandle=10;txHandle=11;cccd=12;
 P p;core.temp=196.4;core.lastRx=now;core.select(Source::Ble,now);
 event(ESP_GATTS_CONNECT_EVT,&p);rx(std::string("\1\0",2),12);
 rx("OT1;55\r\nOT2;100\nREAD\r\n");
 assert(notified=="0,196.4,196.4,55,100\r\n"&&chunks==2&&core.bleHeating);notified.clear();
 app_command("OT2;65",Source::Local);
 publishOutputs();publishOutputs();
 assert(notified=="0,196.4,196.4,55,65\r\n");
 p.read.handle=11;event(ESP_GATTS_READ_EVT,&p);assert(readBack==notified);
 p.read.handle=12;event(ESP_GATTS_READ_EVT,&p);assert(readBack==std::string("\1\0",2));
 notified.clear();rx("READ;POLL\n");assert(notified==std::string("0,196.4,196.4,55,65\r\n"));
 notified.clear();rx("OT1;30");publishOutputs();assert(notified.empty());
 rx("READ;POLL\n");assert(notified=="0,196.4,196.4,30,65\r\n");
 P other;other.connect.link_role=0;other.disconnect.conn_id=8;
 event(ESP_GATTS_CONNECT_EVT,&other);event(ESP_GATTS_DISCONNECT_EVT,&other);
 assert(core.heat==30&&!core.cooling&&connected);
 app_command("MARK;Charge",Source::Local);now+=12000;core.lastRx=now;
 event(ESP_GATTS_DISCONNECT_EVT,&p);assert(!connected&&!core.heat&&core.cooling&&core.running);
 auto epoch=core.controlEpoch,rev=core.controlRevision;
 assert(!app_command("NEWROAST",Source::Local,epoch,rev-1).empty()&&core.running);
 assert(app_command("NEWROAST",Source::Local,epoch,rev).empty());
 assert(rows.size()==2&&rows[0].event==Charge&&rows.back().end&&rows.back().event==-2&&rows.back().sec==12);
 assert(app_command("COOL;0",Source::Local).empty());assert(app_command("MARK;Charge",Source::Local).empty());
 assert(rows.size()==3&&rows[2].event==Charge&&rows[2].session!=rows[0].session);
 puts("PASS: simulated GATT RX, MTU 23, notify on local change, poll-only feedback, real disconnect vs meter disconnect, stale screen, SD partial close without false DROP and next CHARGE");
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp=Path(d)/'link.cpp';cpp.write_text(shim)
    exe=Path(d)/'link'
    subprocess.run(['g++','-std=c++17','-no-pie','-fsanitize=address,undefined','-I',root/'main',cpp,root/'main/vendor/pid_v1/PID_v1.cpp','-o',exe],check=True)
    subprocess.run([exe],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
