"""Run the production OTA handler against a real built image with ESP flash/HTTP shims.

The handler itself is extracted unchanged. Flash APIs are simulated, so this
verifies guards, stream integrity and error handling, not physical flash/reboot.
"""
from pathlib import Path
import os,re,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
image=Path(sys.argv[1]) if len(sys.argv)>1 else Path('/tmp/cubean-build-v04/cubean_touch.bin')
source=(root/'main/network.cpp').read_text()
def function(name):
 m=re.search(r'^esp_err_t '+name+r'\([^\n]*\) \{',source,re.M);assert m
 start=m.start();pos=source.index('{',start)+1;depth=1
 while depth:
  if source[pos]=='{':depth+=1
  elif source[pos]=='}':depth-=1
  pos+=1
 return source[start:pos]
shim=r'''
#include "core.hpp"
#include <cassert>
#include <atomic>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>
using namespace cubean;
using esp_err_t=int;using esp_ota_handle_t=int;
constexpr int ESP_OK=0,ESP_FAIL=-1,ESP_ERR_INVALID_ARG=1,ESP_ERR_INVALID_STATE=2,ESP_ERR_TIMEOUT=3,FLASH_ERROR=4,HTTPD_SOCK_ERR_TIMEOUT=-3;
constexpr size_t OTA_WITH_SEQUENTIAL_WRITES=0xfffffffe;
constexpr uint32_t ESP_APP_DESC_MAGIC_WORD=0xabcd5432;constexpr int ESP_IMAGE_HEADER_MAGIC=0xe9,CONFIG_IDF_FIRMWARE_CHIP_ID=0x20;
// Layouts from ESP-IDF 6.1 esp_app_format.h / esp_app_desc.h, with unused fields opaque.
#pragma pack(push,1)
struct esp_image_header_t {uint8_t magic,padding[11];uint16_t chip_id;uint8_t tail[10];};
struct esp_image_segment_header_t {uint32_t load_addr,data_len;};
struct esp_app_desc_t {uint32_t magic_word;uint8_t reserved[12];char version[32],project_name[32];uint8_t tail[176];};
#pragma pack(pop)
static_assert(sizeof(esp_image_header_t)==24&&sizeof(esp_app_desc_t)==256);
static_assert(offsetof(esp_app_desc_t,project_name)==48);
struct esp_partition_t {size_t size=0x600000;};
struct httpd_req_t {size_t content_len=0,pos=0,chunk=2048,interruptAt=SIZE_MAX;bool origin=true,timeoutForever=false,stopDuring=false;int pauses=0;std::vector<uint8_t>bytes;std::string status,error;bool ok=false;};
Core core;struct Lock{};std::atomic<bool> changingNetwork{false};uint64_t clockMs=1000;
uint64_t app_now(){return clockMs;}
esp_partition_t partition;esp_app_desc_t description{};std::vector<uint8_t>valid,written;
int begins=0,aborts=0,ends=0,boots=0,restarts=0,failStage=0;bool partitionPresent=true;
const esp_partition_t*esp_ota_get_next_update_partition(void*){return partitionPresent?&partition:nullptr;}
const esp_app_desc_t*esp_app_get_description(){return &description;}
const char*esp_err_to_name(int e){return e==FLASH_ERROR?"ESP_ERR_FLASH_OP_FAIL":e==ESP_ERR_TIMEOUT?"ESP_ERR_TIMEOUT":e==ESP_ERR_INVALID_STATE?"ESP_ERR_INVALID_STATE":e==ESP_ERR_INVALID_ARG?"ESP_ERR_INVALID_ARG":"ESP_FAIL";}
bool localRequestAllowed(httpd_req_t*r){return r->origin;}
int httpd_req_recv(httpd_req_t*r,char*b,size_t n){
 if(r->timeoutForever||r->pauses>0){if(r->pauses>0)--r->pauses;clockMs+=5000;return HTTPD_SOCK_ERR_TIMEOUT;}
 ++clockMs;if(r->stopDuring&&r->pos>=4000){core.command("ESTOP",Source::Local,app_now());r->stopDuring=false;return HTTPD_SOCK_ERR_TIMEOUT;}
 if(r->pos>=r->interruptAt||r->pos>=r->bytes.size())return 0;
 n=std::min({n,r->chunk,r->bytes.size()-r->pos,r->interruptAt-r->pos});memcpy(b,r->bytes.data()+r->pos,n);r->pos+=n;return int(n);
}
esp_err_t esp_ota_begin(const esp_partition_t*,size_t n,esp_ota_handle_t*h){assert(n==OTA_WITH_SEQUENTIAL_WRITES);++begins;*h=7;return failStage==1?FLASH_ERROR:ESP_OK;}
esp_err_t esp_ota_write(esp_ota_handle_t h,const void*b,size_t n){assert(h==7);if(failStage==2)return FLASH_ERROR;auto*p=static_cast<const uint8_t*>(b);written.insert(written.end(),p,p+n);return ESP_OK;}
esp_err_t esp_ota_end(esp_ota_handle_t h){assert(h==7);++ends;if(failStage==3||written!=valid)return FLASH_ERROR;return ESP_OK;}
esp_err_t esp_ota_abort(esp_ota_handle_t h){assert(h==7);++aborts;return ESP_OK;}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t*){if(failStage==4)return FLASH_ERROR;++boots;return ESP_OK;}
constexpr int pdPASS=1;void restartTask(void*){++restarts;}int xTaskCreate(void(*)(void*),const char*,int,void*,int,void*){++restarts;return pdPASS;}
struct cJSON{bool ok=false;};cJSON*cJSON_CreateObject(){return new cJSON;}
void boolean(cJSON*j,const char*,bool b){j->ok=b;}void cJSON_AddStringToObject(cJSON*,const char*,const char*){}
esp_err_t json(httpd_req_t*r,cJSON*j){r->ok=j->ok;delete j;return ESP_OK;}
esp_err_t error(httpd_req_t*r,const char*status,const char*detail){r->status=status;r->error=detail;return ESP_OK;}
'''
shim+=function('update')
shim+=r'''
httpd_req_t reset(){core=Core{};clockMs=1000;begins=aborts=ends=boots=restarts=failStage=0;written.clear();changingNetwork=false;partitionPresent=true;httpd_req_t r;r.bytes=valid;r.content_len=valid.size();return r;}
void rejected(const httpd_req_t&r){assert(!r.ok&&!r.error.empty()&&!boots&&!restarts&&!core.maintenance);}
int main(int argc,char**argv){
 assert(argc==2);std::ifstream f(argv[1],std::ios::binary);assert(f);valid={std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};assert(valid.size()>1024);
 memcpy(&description,valid.data()+32,sizeof description);assert(description.magic_word==ESP_APP_DESC_MAGIC_WORD);
 auto r=reset();r.chunk=317;r.pauses=2;update(&r);assert(r.ok&&written==valid&&begins==1&&ends==1&&boots==1&&restarts==1&&aborts==0&&core.maintenance);
 for(int i=0;i<7;i++){r=reset();if(i==0)core.heat=1;if(i==1)core.running=true;if(i==2)core.cooling=true;if(i==3)core.fault=true;if(i==4){core.panelPresent=true;core.panelSeen=app_now();}if(i==5)core.armed=true;if(i==6)changingNetwork=true;update(&r);rejected(r);assert(!begins&&r.status=="409 Conflict");}
 r=reset();r.origin=false;update(&r);rejected(r);assert(!begins&&r.status=="403 Forbidden");
 for(int i=0;i<4;i++){r=reset();if(i==0)r.bytes[0]=0xff;if(i==1)r.bytes[12]^=1;if(i==2)r.bytes[32]^=1;if(i==3)r.bytes[80]^=1;update(&r);rejected(r);assert(!begins&&r.error.find("validating header")!=std::string::npos);}
 // Same ESP32-S31 chip does not make Waveshare or the touch/MCP edition compatible.
 for(const char*name:{"cubean_touch","cubean_viewe_touch"}){r=reset();memset(r.bytes.data()+80,0,32);memcpy(r.bytes.data()+80,name,strlen(name));update(&r);rejected(r);assert(!begins&&r.error.find("VIEWE Full")!=std::string::npos);}
 for(size_t length:{size_t(10),size_t(0x600001)}){r=reset();r.content_len=length;update(&r);rejected(r);assert(!begins);}
 r=reset();partitionPresent=false;update(&r);rejected(r);assert(!begins);
 for(size_t interrupt:{size_t(40),size_t(12000)}){r=reset();r.interruptAt=interrupt;update(&r);rejected(r);assert(r.error.find("connection ended")!=std::string::npos);assert(aborts==(interrupt>288));}
 r=reset();r.timeoutForever=true;update(&r);rejected(r);assert(!begins&&r.error.find("180 seconds")!=std::string::npos);
 r=reset();r.stopDuring=true;update(&r);rejected(r);assert(aborts==1&&core.cooling&&r.error.find("no longer idle")!=std::string::npos);
 r=reset();r.bytes.back()^=1;update(&r);rejected(r);assert(ends==1&&r.error.find("verifying image")!=std::string::npos);
 for(int stage=1;stage<=4;stage++){r=reset();failStage=stage;update(&r);rejected(r);assert(r.error.find("ESP_ERR_FLASH_OP_FAIL")!=std::string::npos);assert(aborts==(stage==2));}
 std::cout<<"PASS: production OTA handler with actual "<<valid.size()<<"-byte image; complete exact-byte stream and boot selection; partial reads and temporary socket timeouts; idle/origin/size/chip/project/descriptor guards; interrupted upload, timeout, physical STOP, corrupt image and flash/validation/boot-selection failure; old firmware retained on every failed path. Flash APIs simulated; board update/reboot not tested.\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
 cpp=Path(temp)/'ota.cpp';exe=Path(temp)/'ota';cpp.write_text(shim)
 subprocess.run(['g++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'main'),str(cpp),str(root/'main/vendor/pid_v1/PID_v1.cpp'),'-o',str(exe)],check=True)
 subprocess.run([str(exe),str(image)],check=True,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
