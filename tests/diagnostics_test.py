"""Run the production diagnostics and download handler with RTC/NVS/HTTP shims.
Checks report semantics and failed storage; physical reset retention is not emulated.
"""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
network=(root/'main/network.cpp').read_text()
start=network.index('esp_err_t diagnostics(httpd_req_t *r) {')
pos=network.index('{',start)+1;depth=1
while depth:
    if network[pos]=='{':depth+=1
    elif network[pos]=='}':depth-=1
    pos+=1
shim=r'''
#include <cassert>
#include <cstring>
#include <iostream>
#include <map>
#include <mutex>
#include <vector>
#include "core.hpp"
#include "cJSON.h"
using esp_err_t=int;using nvs_handle_t=int;using portMUX_TYPE=std::mutex;
constexpr int ESP_OK=0,NVS_READWRITE=1,MALLOC_CAP_INTERNAL=1,MALLOC_CAP_8BIT=2;
enum{ESP_RST_UNKNOWN,ESP_RST_POWERON,ESP_RST_EXT,ESP_RST_SW,ESP_RST_PANIC,ESP_RST_INT_WDT,ESP_RST_TASK_WDT,ESP_RST_WDT,ESP_RST_DEEPSLEEP,ESP_RST_BROWNOUT,ESP_RST_SDIO,ESP_RST_USB,ESP_RST_JTAG,ESP_RST_EFUSE,ESP_RST_PWR_GLITCH,ESP_RST_CPU_LOCKUP};
#define RTC_NOINIT_ATTR
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(p) ((p)->lock())
#define portEXIT_CRITICAL(p) ((p)->unlock())
int fakeReason=ESP_RST_POWERON,writes=0;uint64_t clockMs=1000;
bool failOpen=false,failWrite=false,failCommit=false;
std::vector<unsigned char> savedBlob,pendingBlob;
uint64_t app_now(){return clockMs;}
const char*app_boot_id(){return "0123456789abcdef";}
int esp_reset_reason(){return fakeReason;}
struct Description{char version[32]="0.5.2";};
const Description*esp_app_get_description(){static Description d;return &d;}
unsigned esp_get_free_heap_size(){return 300000;}
unsigned esp_get_minimum_free_heap_size(){return 200000;}
unsigned heap_caps_get_free_size(unsigned){return 90000;}
unsigned heap_caps_get_minimum_free_size(unsigned){return 80000;}
unsigned heap_caps_get_largest_free_block(unsigned){return 60000;}
int nvs_open(const char*n,int,nvs_handle_t*h){assert(std::string(n)=="cubean_diag");if(failOpen)return -1;*h=1;return ESP_OK;}
int nvs_get_blob(int,const char*k,void*out,size_t*n){assert(std::string(k)=="last_restart");if(savedBlob.empty()||*n<savedBlob.size())return -1;*n=savedBlob.size();memcpy(out,savedBlob.data(),*n);return ESP_OK;}
int nvs_set_blob(int,const char*,const void*data,size_t n){++writes;if(failWrite)return -1;auto*p=static_cast<const unsigned char*>(data);pendingBlob={p,p+n};return ESP_OK;}
int nvs_commit(int){if(failCommit)return -1;savedBlob=pendingBlob;return ESP_OK;}
void nvs_close(int){pendingBlob.clear();}
'''
with tempfile.TemporaryDirectory() as td:
    t=Path(td)
    for name in ['esp_app_desc.h','esp_attr.h','esp_heap_caps.h','esp_system.h','nvs.h']:
        (t/name).write_text('#pragma once\n')
    shim+='\n#include "'+str(root/'main/diagnostics.cpp')+'"\n'
    shim+=r'''
struct httpd_req_t{bool origin=true;std::string status,type,body;std::map<std::string,std::string>headers;};
bool localRequestAllowed(httpd_req_t*r){return r->origin;}
int error(httpd_req_t*r,const char*status,const char*message){r->status=status;r->body=message;return 0;}
void httpd_resp_set_type(httpd_req_t*r,const char*v){r->type=v;}
void httpd_resp_set_hdr(httpd_req_t*r,const char*k,const char*v){r->headers[k]=v;}
int httpd_resp_send(httpd_req_t*r,const char*p,size_t n){r->body.assign(p,n);return 0;}
'''+network[start:pos]+r'''
void boot(int why){fakeReason=why;clockMs=1000;diagnostics_boot();diagnostics_load();}
std::string serialize(){return app_diagnostics_json();}
cJSON*report(){auto*p=cJSON_Parse(serialize().c_str());assert(p);return p;}
cJSON*field(cJSON*j,const char*k){auto*v=cJSON_GetObjectItemCaseSensitive(j,k);assert(v);return v;}
int main(){
 cubean::Core c;memset(&retained,0,sizeof retained);boot(ESP_RST_POWERON);
 assert(!previousAvailable&&!valid(lastUnexpected)&&writes==0);
 c.temp=35;c.lastRx=clockMs;c.session=3;c.count=720;c.events[cubean::Drop]=720;c.cooling=true;
 diagnostics_sample(c);diagnostics_control("MARK;DROP",cubean::Source::Local,1);
 clockMs=301000;diagnostics_control("COOL;0",cubean::Source::Local,0);
 c.cooling=false;c.fan=0;diagnostics_sample(c);diagnostics_control("COOL;0",cubean::Source::Local,1);
 int count=current().count;assert(!diagnostics_control("READ",cubean::Source::Ble,0)&&current().count==unsigned(count));
 auto unchanged=c.packet(clockMs);
 boot(ESP_RST_TASK_WDT);assert(previousAvailable&&valid(lastUnexpected)&&persisted&&writes==1);
 assert(lastUnexpected.trace.snapshot.elapsed==720&&!lastUnexpected.trace.snapshot.cooling);
 assert(serialize().find("COOL;0")!=std::string::npos&&serialize().find("Task watchdog")!=std::string::npos);
 assert(c.packet(clockMs)==unchanged); // Diagnostics never issue output commands.
 auto*j=report();assert(!strcmp(field(j,"bootId")->valuestring,"0123456789abcdef"));assert(cJSON_IsTrue(field(j,"previousBootTraceAvailable")));cJSON_Delete(j);
 auto durable=savedBlob;boot(ESP_RST_POWERON);assert(!previousAvailable&&persisted&&savedBlob==durable&&writes==1);
 assert(app_diagnostics_text().find("COOL;0")!=std::string::npos);
 boot(ESP_RST_SW);assert(savedBlob==durable&&writes==1);
 // Unknown input and nonnumeric values must not enter the retained log.
 diagnostics_control("PASSWORD;very-private",cubean::Source::Web,0);
 diagnostics_control("COOL;very-private",cubean::Source::Web,0);
 diagnostics_control("PID;very-private",cubean::Source::Web,0);
 assert(serialize().find("very-private")==std::string::npos);
 // An interrupted RTC write falls back to the prior completed slot.
 int recent=latest(retained);retained.slots[1-recent].magic=0;
 boot(ESP_RST_PANIC);assert(previousAvailable&&lastUnexpected.reason==ESP_RST_PANIC);
 failOpen=true;boot(ESP_RST_BROWNOUT);assert(valid(lastUnexpected)&&!persisted&&lastUnexpected.reason==ESP_RST_BROWNOUT);
 assert(app_diagnostics_text().find("RAM only")!=std::string::npos);failOpen=false;
 failWrite=true;boot(ESP_RST_INT_WDT);assert(!persisted);failWrite=false;
 failCommit=true;boot(ESP_RST_CPU_LOCKUP);assert(!persisted);failCommit=false;
 // Invalid retained data is reported as missing, not interpreted as a cause.
 memset(&retained,0xa5,sizeof retained);boot(ESP_RST_TASK_WDT);assert(!previousAvailable&&!lastUnexpected.traceAvailable);
 assert(app_diagnostics_text().find("Recent action before that reset: Not captured")!=std::string::npos);
 j=report();auto*crash=field(j,"lastUnexpectedReset");assert(cJSON_IsNull(field(crash,"beforeReset")));cJSON_Delete(j);
 savedBlob[0]^=1;boot(ESP_RST_POWERON);assert(!valid(lastUnexpected));
 httpd_req_t r;assert(diagnostics(&r)==0);assert(r.type=="application/json"&&r.headers["Cache-Control"]=="no-store");
 assert(r.headers["Content-Disposition"].find("Cubean_restart_report.json")!=std::string::npos);
 j=cJSON_Parse(r.body.c_str());assert(j);cJSON_Delete(j);
 r={};r.origin=false;diagnostics(&r);assert(r.status=="403 Forbidden");
 std::cout<<"PASS: production reset diagnostics, DROP/COOL trace, watchdog/panic/brownout classification, persistence across power and OTA restarts, interrupted/corrupt trace, NVS open/write/commit failure, no output changes, credential exclusion and protected JSON download (hardware APIs simulated)\n";
}
'''
    (t/'test.cpp').write_text(shim)
    cjson=root/'managed_components/espressif__cjson/cJSON'
    cmd=['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
         '-I'+str(t),'-I'+str(root/'main'),'-I'+str(root/'tests/ui_preview'),'-I'+str(cjson),
         str(t/'test.cpp'),str(cjson/'cJSON.c'),str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(t/'test')]
    subprocess.run(cmd,check=True)
    subprocess.run([str(t/'test')],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0','UBSAN_OPTIONS':'halt_on_error=1'})
