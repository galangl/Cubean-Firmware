#include "app.hpp"
#include "restart_trace.hpp"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "nvs.h"
#include "cJSON.h"
#include <cstdio>

namespace {
using namespace cubean::restart;
RTC_NOINIT_ATTR Store retained;
portMUX_TYPE traceMux=portMUX_INITIALIZER_UNLOCKED;
Record beforeBoot{};
Crash lastUnexpected{};
int reason=ESP_RST_UNKNOWN;
bool previousAvailable=false,persisted=false;

const char*reasonName(int r){
 switch(r){
 case ESP_RST_POWERON:return "Power on";case ESP_RST_EXT:return "External reset";
 case ESP_RST_SW:return "Software restart";case ESP_RST_PANIC:return "Software panic / exception";
 case ESP_RST_INT_WDT:return "Interrupt watchdog";case ESP_RST_TASK_WDT:return "Task watchdog";
 case ESP_RST_WDT:return "Watchdog";case ESP_RST_DEEPSLEEP:return "Deep-sleep wake";
 case ESP_RST_BROWNOUT:return "Brownout / supply voltage";case ESP_RST_SDIO:return "SDIO reset";
 case ESP_RST_USB:return "USB reset";case ESP_RST_JTAG:return "JTAG reset";
 case ESP_RST_EFUSE:return "eFuse error";case ESP_RST_PWR_GLITCH:return "Power glitch";
 case ESP_RST_CPU_LOCKUP:return "CPU lockup";default:return "Unknown";
 }
}
bool unexpected(int r){return r!=ESP_RST_POWERON&&r!=ESP_RST_SW&&r!=ESP_RST_DEEPSLEEP;}
Record current(){portENTER_CRITICAL(&traceMux);int i=latest(retained);Record r=i<0?Record{}:retained.slots[i];portEXIT_CRITICAL(&traceMux);return r;}
void number(cJSON*j,const char*k,double n){if(std::isfinite(n))cJSON_AddNumberToObject(j,k,n);else cJSON_AddNullToObject(j,k);}
cJSON*recordJson(const Record&r){
 auto*j=cJSON_CreateObject();cJSON_AddStringToObject(j,"firmware",r.firmware);auto&s=r.snapshot;
 number(j,"uptimeMs",s.uptimeMs);number(j,"session",s.session);number(j,"elapsedSeconds",s.elapsed);number(j,"samples",s.samples);
 number(j,"temperatureC",s.temperature);number(j,"heat",s.heat);number(j,"fan",s.fan);number(j,"drum",s.drum);
 cJSON_AddBoolToObject(j,"cooling",s.cooling);cJSON_AddBoolToObject(j,"running",s.running);cJSON_AddBoolToObject(j,"pid",s.pid);cJSON_AddBoolToObject(j,"fault",s.fault);
 number(j,"controlSource",s.owner);number(j,"freeHeapBytes",s.freeHeap);number(j,"minimumFreeHeapBytes",s.minFreeHeap);
 number(j,"freeInternalBytes",s.freeInternal);number(j,"minimumFreeInternalBytes",s.minFreeInternal);number(j,"largestInternalBlockBytes",s.largestInternal);
 auto*a=cJSON_AddArrayToObject(j,"actions");
 const char*stages[]={"requested","applied","rejected","system"};
 for(size_t i=0;i<r.count;i++){auto*o=cJSON_CreateObject();auto&e=r.actions[i];number(o,"uptimeMs",e.uptimeMs);number(o,"source",e.source);cJSON_AddStringToObject(o,"stage",e.stage<4?stages[e.stage]:"unknown");cJSON_AddStringToObject(o,"action",e.label);cJSON_AddItemToArray(a,o);}
 return j;
}
}

void diagnostics_boot(){
 beforeBoot={};lastUnexpected={};persisted=false;
 reason=esp_reset_reason();int i=latest(retained);
 // Power-on RAM is unspecified. Never attribute a stale retained trace to it.
 previousAvailable=reason!=ESP_RST_POWERON&&reason!=ESP_RST_UNKNOWN&&i>=0;
 if(previousAvailable)beforeBoot=retained.slots[i];
 std::memset(&retained,0,sizeof retained);Record r{};
 std::snprintf(r.firmware,sizeof r.firmware,"%s",esp_app_get_description()->version);
 append(r,"Boot",255,3,app_now());commit(retained,r);
}
void diagnostics_load(){
 nvs_handle_t h;bool opened=nvs_open("cubean_diag",NVS_READWRITE,&h)==ESP_OK;
 size_t n=sizeof lastUnexpected;
 if(!opened||nvs_get_blob(h,"last_restart",&lastUnexpected,&n)!=ESP_OK||n!=sizeof lastUnexpected||!valid(lastUnexpected))lastUnexpected={};
 if(unexpected(reason)){
  lastUnexpected={};lastUnexpected.reason=reason;lastUnexpected.traceAvailable=previousAvailable;
  if(previousAvailable)lastUnexpected.trace=beforeBoot;
  seal(lastUnexpected);
  persisted=opened&&nvs_set_blob(h,"last_restart",&lastUnexpected,sizeof lastUnexpected)==ESP_OK&&nvs_commit(h)==ESP_OK;
 }else persisted=valid(lastUnexpected);
 if(opened)nvs_close(h);
}
const char*app_reset_reason(){return reasonName(reason);}
void diagnostics_note(const char*label,int source,int stage){
 portENTER_CRITICAL(&traceMux);int i=latest(retained);Record r=i<0?Record{}:retained.slots[i];
 append(r,label,uint8_t(source),uint8_t(stage),app_now());commit(retained,r);portEXIT_CRITICAL(&traceMux);
}
bool diagnostics_control(const std::string&line,cubean::Source source,int stage){
 // Don't retain arbitrary incoming text, Wi-Fi credentials or roast notes.
 std::string s=line.substr(0,47);for(char&c:s)if(c>='a'&&c<='z')c-=32;
 if(s=="READ"||s.rfind("CHAN",0)==0||s.rfind("UNITS",0)==0)return false;
 std::string label="Other control command";auto split=s.find(';');auto command=s.substr(0,split);
 auto arg=split==std::string::npos?std::string{}:s.substr(split+1);
 if(command=="OFF"||command=="ESTOP")label=command;
 else if(command=="OT1"||command=="OT2"||command=="DRUM"||command=="COOL"||command=="FILTER"){
  label=command;bool numeric=!arg.empty()&&arg.size()<=5;
  for(char c:arg)numeric=numeric&&c>='0'&&c<='9';
  if(numeric)label+=';'+arg;
 }else if(command=="MARK"){
  label="MARK";for(auto*event:cubean::eventNames){std::string name=event;for(char&c:name)if(c>='a'&&c<='z')c-=32;if(arg==name)label+=';'+name;}
 }else if(command=="PID"||command=="PREHEAT"||command=="CONTROL")label=command;
 diagnostics_note(label.c_str(),int(source),stage);
 return true;
}
void diagnostics_sample(const cubean::Core&c){
 Snapshot s{};s.uptimeMs=app_now();s.session=c.session;s.elapsed=c.elapsed(s.uptimeMs);s.samples=c.count;s.temperature=c.temp;
 s.heat=c.heat;s.fan=c.fan;s.drum=c.drum;s.cooling=c.cooling;s.running=c.running;s.pid=c.pid;s.fault=c.fault;s.owner=int(c.owner);
 s.freeHeap=esp_get_free_heap_size();s.minFreeHeap=esp_get_minimum_free_heap_size();
 constexpr uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
 s.freeInternal=heap_caps_get_free_size(caps);s.minFreeInternal=heap_caps_get_minimum_free_size(caps);s.largestInternal=heap_caps_get_largest_free_block(caps);
 portENTER_CRITICAL(&traceMux);int i=latest(retained);Record r=i<0?Record{}:retained.slots[i];r.snapshot=s;commit(retained,r);portEXIT_CRITICAL(&traceMux);
}
std::string app_diagnostics_text(){
 auto r=current();char b[640];auto&s=r.snapshot;
 const auto*old=valid(lastUnexpected)?&lastUnexpected:nullptr;
 const Record*trace=old&&old->traceAvailable?&old->trace:nullptr;
 const char*action=trace&&trace->count?trace->actions[trace->count-1].label:"Not captured";
 std::snprintf(b,sizeof b,"This boot: %s\nUptime: %llu min %02llu sec  |  Firmware %s\nInternal RAM: %u bytes free; minimum %u\nLargest internal block: %u bytes\n\nLast unexpected reset: %s\nRecent action before that reset: %s\nReport saved: %s\n\nWeb Update > Download restart report\nA report identifies reset type; it does not prove its cause.",reasonName(reason),(unsigned long long)(app_now()/60000),(unsigned long long)(app_now()/1000%60),esp_app_get_description()->version,unsigned(s.freeInternal),unsigned(s.minFreeInternal),unsigned(s.largestInternal),old?reasonName(old->reason):"None recorded",old?action:"Not captured",old?(persisted?"Yes":"RAM only - download before power off"):"No unexpected reset recorded");
 return b;
}
std::string app_diagnostics_json(){
 auto*j=cJSON_CreateObject();number(j,"schema",1);cJSON_AddStringToObject(j,"firmware",esp_app_get_description()->version);
 cJSON_AddStringToObject(j,"bootId",app_boot_id());
 number(j,"resetReasonCode",reason);cJSON_AddStringToObject(j,"resetReason",reasonName(reason));number(j,"uptimeMs",app_now());
 cJSON_AddItemToObject(j,"current",recordJson(current()));
 cJSON_AddBoolToObject(j,"previousBootTraceAvailable",previousAvailable);
 if(previousAvailable)cJSON_AddItemToObject(j,"previousBoot",recordJson(beforeBoot));else cJSON_AddNullToObject(j,"previousBoot");
 if(valid(lastUnexpected)){
  auto*o=cJSON_AddObjectToObject(j,"lastUnexpectedReset");number(o,"resetReasonCode",lastUnexpected.reason);cJSON_AddStringToObject(o,"resetReason",reasonName(lastUnexpected.reason));cJSON_AddBoolToObject(o,"persisted",persisted);cJSON_AddBoolToObject(o,"traceAvailable",lastUnexpected.traceAvailable);
  if(lastUnexpected.traceAvailable)cJSON_AddItemToObject(o,"beforeReset",recordJson(lastUnexpected.trace));else cJSON_AddNullToObject(o,"beforeReset");
 }else cJSON_AddNullToObject(j,"lastUnexpectedReset");
 cJSON_AddStringToObject(j,"scope","Reset classification and recent sampled state; not a crash backtrace. Retained state may be lost on power failure. No credentials or roast notes are included.");
 char*p=cJSON_PrintUnformatted(j);std::string result=p?p:"{}";cJSON_free(p);cJSON_Delete(j);return result;
}
