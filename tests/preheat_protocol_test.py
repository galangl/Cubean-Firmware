"""Actual production WebSocket handler + actual cJSON and Core, host socket shims."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'main/network.cpp').read_text()
start=source.index('esp_err_t websocket(httpd_req_t *r) {')
pos=source.index('{',start)+1;depth=1
while depth:
    if source[pos]=='{':depth+=1
    elif source[pos]=='}':depth-=1
    pos+=1
shim=r'''
#include "core.hpp"
#include "assist_protocol.hpp"
#include "cJSON.h"
#include <cassert>
#include <cstring>
#include <iostream>
using namespace cubean;
using esp_err_t=int;constexpr int ESP_OK=0,ESP_FAIL=-1,HTTPD_WS_TYPE_TEXT=1;
struct Client{Source source=Source::Web;int fd=7;uint32_t epoch=1;};
struct httpd_req_t{void*sess_ctx=nullptr;std::string input,output;};
struct httpd_ws_frame_t{int type;size_t len;uint8_t*payload;};
int httpd_ws_recv_frame(httpd_req_t*r,httpd_ws_frame_t*f,size_t n){f->len=r->input.size();if(n)memcpy(f->payload,r->input.data(),f->len);return ESP_OK;}
const std::string networkAPName="Cubean-test";Core core;struct Lock{};uint64_t app_now(){return 1000;}
bool owns(Client*c){return core.ownsNetwork(c->source,c->fd,c->epoch);}
bool claim(Client*c){return core.claimNetwork(c->source,c->fd,app_now());}
const char*str(cJSON*j,const char*k){auto*v=cJSON_GetObjectItemCaseSensitive(j,k);return cJSON_IsString(v)?v->valuestring:"";}
void boolean(cJSON*j,const char*k,bool b){cJSON_AddBoolToObject(j,k,b);}
esp_err_t send(httpd_req_t*r,cJSON*j){char*s=cJSON_PrintUnformatted(j);r->output=s;free(s);cJSON_Delete(j);return ESP_OK;}
cJSON*state(Client*,cJSON*){return cJSON_CreateObject();}void publishEvents(httpd_req_t*,Client*){}
std::string app_command(const std::string&s,Source src,uint32_t epoch,uint32_t rev){return src==Source::Web?core.webCommand(s,epoch,rev,app_now()):core.command(s,src,app_now());}
'''+source[start:pos]+r'''
Client client;
void reset(){core=Core{};core.temp=25;core.lastRx=1000;client={};}
bool request(std::string fields,bool stale=false){
 httpd_req_t r;r.sess_ctx=&client;r.input="{\"id\":7,\"epoch\":"+std::to_string(core.controlEpoch)+",\"revision\":"+std::to_string(core.controlRevision-(stale?1:0))+","+fields+"}";
 assert(websocket(&r)==ESP_OK);auto*j=cJSON_Parse(r.output.c_str());assert(j);bool ok=cJSON_IsTrue(cJSON_GetObjectItem(j,"ok"));assert(cJSON_GetObjectItem(j,"id")->valueint==7);if(!ok)assert(cJSON_IsString(cJSON_GetObjectItem(j,"error")));cJSON_Delete(j);return ok;
}
int main(){
 reset();assert(request("\"command\":\"preheat\",\"value\":200,\"fast\":true,\"holdMinutes\":3"));
 assert(core.warmup.fast&&core.warmup.ramping&&core.warmup.minutes==3);
 assert(!request("\"command\":\"newRoast\""));
 assert(!request("\"command\":\"newRoast\",\"confirm\":true",true)&&core.preheating);
 assert(request("\"command\":\"newRoast\",\"confirm\":true")&&core.cooling&&!core.pid);
 reset();
 for(auto extra:{"\"fast\":true","\"holdMinutes\":3","\"fast\":0,\"holdMinutes\":3","\"fast\":true,\"holdMinutes\":2.5","\"fast\":false,\"holdMinutes\":16"}){
  assert(!request(std::string("\"command\":\"preheat\",\"value\":200,")+extra)&&!core.pid);
 }
 reset();assert(request("\"command\":\"preheat\",\"value\":205"));assert(core.preheating&&core.pid&&core.setpoint==205&&!core.running&&core.fan==30&&core.drum==2);
 core.heat=42;assert(request("\"command\":\"mark\",\"event\":\"CHARGE\""));assert(core.running&&!core.preheating&&!core.pid&&core.heat==42);
 reset();for(auto value:{"null","true","\"200\"","79","221","1e99"}){assert(!request(std::string("\"command\":\"preheat\",\"value\":")+value));assert(!core.pid&&!core.heat);}
 assert(!request("\"command\":\"preheat\",\"value\":200",true));
 const std::string config="\"command\":\"controlConfig\",\"kind\":1,\"kp\":2,\"ki\":0.01,\"kd\":0,\"limit\":60,\"slew\":5,\"period\":1000,\"b0\":0.03,\"wc\":0.03,\"wo\":0.15,\"fan\":35,\"band\":2,\"dwell\":15,\"timeout\":30";
 assert(request(config));assert(core.control.kind==1&&core.kp==2&&core.control.preheatFan==35&&!core.heat&&!core.pid);
 auto saved=core.controlConfigLine();assert(!request(config.substr(0,config.rfind(','))));assert(core.controlConfigLine()==saved);
 for(auto key:{"kind","kp","ki","kd","limit","slew","period","b0","wc","wo","fan","band","dwell","timeout"}){
  std::string bad=config;size_t p=bad.find(std::string("\"")+key+"\":")+strlen(key)+3,q=bad.find(',',p);bad.replace(p,q==std::string::npos?q:q-p,"1e99");assert(!request(bad));assert(core.controlConfigLine()==saved);
 }
 assert(!request(config,true));assert(request("\"command\":\"setTarget\",\"value\":195"));assert(core.setpoint==195&&!core.pid);
 assert(!request("\"command\":\"automatic\",\"value\":1"));assert(request("\"command\":\"automatic\",\"value\":true"));assert(core.pid);
 assert(!request(config));assert(request("\"command\":\"automatic\",\"value\":false"));assert(!core.pid&&!core.heat);
 assert(request("\"command\":\"preheat\",\"value\":200"));core.heat=30;assert(request("\"command\":\"cancelPreheat\"",true));assert(!core.preheating&&!core.pid&&!core.heat&&core.fan==35);
 reset();core.temp=NAN;assert(!request("\"command\":\"preheat\",\"value\":200"));assert(!request("\"command\":\"automatic\",\"value\":true"));
 std::cout<<"PASS: production WebSocket JSON -> actual Core preheat/Charge/config/hold/cancel, strict types/ranges/required fields, no heating from setting edits, stale revisions rejected, emergency cancel accepted, fresh temperature enforced without manual confirmation\n";
}
'''
cjson=root/'managed_components/espressif__cjson/cJSON'
assert (cjson/'cJSON.c').is_file(), 'Run idf.py reconfigure to resolve cJSON first.'
with tempfile.TemporaryDirectory() as temp:
    cpp=Path(temp)/'protocol.cpp';exe=Path(temp)/'test';obj=Path(temp)/'cjson.o';cpp.write_text(shim)
    subprocess.run(['gcc','-fsanitize=address,undefined','-c',str(cjson/'cJSON.c'),'-o',str(obj)],check=True)
    subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'main'),'-I',str(cjson),str(cpp),str(obj),str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
