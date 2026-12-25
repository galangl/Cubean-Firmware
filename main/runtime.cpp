#include "app.hpp"
#include "audio_file.hpp"
#include "crack_web.hpp"
#include "crack_archive.hpp"
#include "esp_vfs_fat.h"
#include "probe_log.hpp"
#include "driver/uart.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_memory_utils.h"
#include "board_pins.hpp"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <sys/stat.h>
#include "roast_file.hpp"
#include "file_overlay.hpp"
#include <new>
rsp::Reading* rsp::history=nullptr;
#include "nvs.h"
#include "cJSON.h"
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <memory>
using namespace cubean;
Core core;
static char bootId[17]{};
const char* app_boot_id(){return bootId;}
SemaphoreHandle_t coreMutex;
bool sdReady=false,sdFailed=false;
static QueueHandle_t logQueue;
std::string sdMount;
int themeId=3,brightness=60,controlStep=5;bool displayF=false,showRor=true;
std::vector<std::string> historyFiles;
std::vector<cubean::Sample> referenceSamples;
std::string referenceName;
static QueueHandle_t historyQueue, filesQueue;
std::vector<roast_files::Entry> storedFiles;
struct FileRequest {char name[roast_files::MaxName+1]{};};
void app_files(const char *name) {
 FileRequest request;
 snprintf(request.name,sizeof request.name,"%s",name);
 xQueueSend(filesQueue,&request,0);
}
static void storage_files(const std::string &name){
 if(name.empty()){
  std::vector<roast_files::Entry> entries;
  xSemaphoreTake(coreMutex,portMAX_DELAY);auto before=storedFiles.size();xSemaphoreGive(coreMutex);
  bool ok=roast_files::list(sdMount,entries);
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  if(!ok)core.notice="Check SD card and Roast Files limit";
  else if(storedFiles.size()==before)storedFiles=std::move(entries);
  xSemaphoreGive(coreMutex);
  return;
 }
 if(!roast_files::validName(name))return;
 std::vector<Sample> points;
 FILE *f=fopen((sdMount+roast_files::Folder+"/"+name).c_str(),"rb");
 if(f){
  long size=fseek(f,0,SEEK_END)==0?ftell(f):0;
  if(size>0&&size_t(size)<=roast_files::MaxBytes){
   rewind(f);
   std::unique_ptr<char[]> data(new(std::nothrow) char[size+1]);
   if(data&&fread(data.get(),1,size,f)==size_t(size)){
    data[size]=0;
    roast_files::curve({data.get(),size_t(size)},points);
   }
  }
  fclose(f);
 }
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 if(!points.empty()){
  referenceSamples=std::move(points);referenceName=name;
  core.notice="Reference loaded - open Roast";
 }else core.notice="No overlay - select a Cubean schema 2 JSON";
 xSemaphoreGive(coreMutex);
}
static bool saveRequested=false;
void app_save_settings(){xSemaphoreTake(coreMutex,portMAX_DELAY);saveRequested=true;xSemaphoreGive(coreMutex);}
void app_history(int index){xQueueSend(historyQueue,&index,0);}
uint64_t app_now(){return esp_timer_get_time()/1000;}
static LogRow capture_row(int event,bool end){
 LogRow r{core.session,core.elapsed(app_now()),core.fresh(app_now())?core.temp:NAN,core.ror,core.heat,core.fan,core.drum,core.cooling,event,end};
 if(rsp::history&&core.count&&core.samples[core.count-1].sec==r.sec)r.meter=rsp::history[core.count-1];
 snprintf(r.beans,sizeof r.beans,"%s",core.beans.c_str());snprintf(r.notes,sizeof r.notes,"%s",core.notes.c_str());r.weight=core.weight;
 return r;
}
static void enqueue_row(const LogRow&r){
 if(xQueueSend(logQueue,&r,0)!=pdTRUE){
  sdFailed=true;core.notice="SD queue full - recording incomplete";
  if(r.event==Charge && roast_audio::capture.active())roast_audio::capture.finish("SD queue full");
 }
}
static void log_row(int event,bool end=false){enqueue_row(capture_row(event,end));}
std::string app_command(const std::string &s,Source source,uint32_t epoch,uint32_t revision){
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 if(source==Source::ArtisanWS&&(!core.networkActive||core.owner!=source||epoch!=core.controlEpoch)){xSemaphoreGive(coreMutex);return "# ERR network control lease expired\r\n";}
 // Freeze the old batch before resetting its clock or clearing its samples.
 bool restarting=s=="NEWROAST"&&core.running;
 LogRow partial{};if(restarting)partial=capture_row(-2,true);
 auto old=core.events;auto session=core.session;auto h=core.heat,f=core.fan,d=core.drum;bool c=core.cooling;
 bool traced=diagnostics_control(s,source,0);
 std::string result;
 if(source==Source::Local&&epoch&&(epoch!=core.controlEpoch||revision!=core.controlRevision))
  result="# ERR Controls changed. Review the current values and adjust again.\r\n";
 else if((source==Source::Web || source==Source::Local) && (s.rfind("FC_ACCEPT;",0)==0 || s.rfind("FC_FALSE!;",0)==0 || s.rfind("FC_REJECT;",0)==0))
  result=crack::respond(crack::panel,core,s.rfind("FC_ACCEPT;",0)==0,s.substr(10),
                        app_boot_id(),epoch,revision,app_now(),source,s.rfind("FC_FALSE!;",0)==0);
 else result=source==Source::Web?core.webCommand(s,epoch,revision,app_now()):core.command(s,source,app_now());
 if(traced){diagnostics_sample(core);diagnostics_control(s,source,result.empty()?1:2);}
 auto& micPanel=crack::panel;
 if(session==core.session && session==micPanel.session && result.empty()){
  if(old[FCs]<0 && core.events[FCs]>=0 && micPanel.enabled && !micPanel.error &&
     (source==Source::Local || source==Source::Web) && crack::window(core,app_now(),true)){
   const auto& r=micPanel.reading;
   if(r.alert || (r.ready && !r.clipped && !r.silent && r.updated && app_now()-r.updated<1000))
    micPanel.batch.mark=core.events[FCs]*1000u;
  }
  if(old[Drop]<0 && core.events[Drop]>=0 && !core.fault)micPanel.finish();
 }
 rsp::running(core.running);
 if(old[Drop]<0 && core.events[Drop]>=0 && session==core.session)crack::history.completed(core);
 roast_audio::capture.observe(core,app_now(),result.empty()&&(s=="OFF"||s=="ESTOP"||s=="NEWROAST"));
 if(result.empty()&&s=="NEWROAST"){
  if(restarting)enqueue_row(partial);
 }else if(core.session!=session)log_row(Charge);
 else for(int i=1;i<EventCount;i++)if(old[i]!=core.events[i])log_row(i,i==Drop);
 if(core.running&&old==core.events&&session==core.session&&(h!=core.heat||f!=core.fan||d!=core.drum||c!=core.cooling))log_row(-1);
 if(sdFailed && roast_audio::capture.pending())roast_audio::capture.stop(app_now(),"SD_ERROR","SD journal unavailable");
 bool sound=result.empty()&&themeId==3&&!roast_audio::capture.active();
 int cue=s.rfind("OT1;",0)==0&&h!=core.heat?1:s.rfind("OT2;",0)==0&&f!=core.fan?0:-1;
 if(!result.empty()&&source==Source::Local)core.notice=result;
 xSemaphoreGive(coreMutex);
 if(sound&&cue>=0)app_sound(cue);
 if(result.empty()&&(s.rfind("CONTROL;CONFIG;",0)==0||(s.rfind("PREHEAT;",0)==0&&s!="PREHEAT;CANCEL")))app_save_settings();
 if(!result.empty()){
  if(source==Source::Ble)ble_reply(result);
  else if(source==Source::Serial)uart_write_bytes(UART_NUM_0,result.data(),result.size());
 }
 return result;
}
void app_select(Source source){xSemaphoreTake(coreMutex,portMAX_DELAY);core.select(source,app_now());xSemaphoreGive(coreMutex);}
void ble_disconnected(){
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 core.bleLost(false);core.blePush=false;
 core.fahrenheit[int(Source::Ble)]=false;
 xSemaphoreGive(coreMutex);
}
static QueueHandle_t rxEvents=nullptr;
static void uart_init(uart_port_t port,int tx,int rx,int baud){
 uart_config_t cfg{};cfg.baud_rate=baud;cfg.data_bits=UART_DATA_8_BITS;cfg.parity=UART_PARITY_DISABLE;
 cfg.stop_bits=UART_STOP_BITS_1;cfg.flow_ctrl=UART_HW_FLOWCTRL_DISABLE;cfg.source_clk=UART_SCLK_DEFAULT;
 ESP_ERROR_CHECK(uart_param_config(port,&cfg));
 ESP_ERROR_CHECK(uart_set_pin(port,tx,rx,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE));
 ESP_ERROR_CHECK(uart_driver_install(port,2048,256,port==UART_NUM_1?64:0,port==UART_NUM_1?&rxEvents:nullptr,0));
}
static void control_task(void*){
 Parser roaster;Lines serial;uint64_t sent=0,diagnosed=0;uint8_t buf[128];
 uint32_t previousReviewLeft=0;
 for(;;){
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  // Command timestamps are sampled under this lock too. An older clock
  // snapshot could underflow a new watchdog, preheat or session timestamp.
  uint64_t now=app_now();
  uart_event_t event;
  while(rxEvents&&xQueueReceive(rxEvents,&event,0)==pdTRUE){
   switch(event.type){
    case UART_FRAME_ERR:++core.framingErrors;break;
    case UART_PARITY_ERR:++core.parityErrors;break;
    case UART_FIFO_OVF:++core.fifoOverflows;break;
    case UART_BUFFER_FULL:++core.bufferFull;break;
    case UART_BREAK:++core.breaks;break;
    default:break;
   }
  }
  int n=uart_read_bytes(UART_NUM_1,buf,sizeof buf,0);
  for(int i=0;i<n;i++)roaster.feed(buf[i],[&](const uint8_t*p){core.receive(p,now);probe::observe(p,now);});
  core.rxBytes=roaster.bytes;core.badChecksums=roaster.badChecksums;
  core.rxRecent=roaster.recent;core.rxRecentCount=roaster.recentCount;core.rxBad=roaster.lastBad;core.rxExpected=roaster.expectedSum;
  auto count=core.count;bool wasRunning=core.running;core.tick(now);
  roast_audio::capture.observe(core,now);
  // Queue the existing status tone at entry and once in the final minute.
  // Audio remains optional, never blocks control, and cannot confirm a run.
  const auto& assist=core.assist;
  const auto left=assist.calPlan.stune&&assist.calState==CalibrationState::Review?assist.phaseLeft(now):0;
  const bool reviewCue=left&&(!previousReviewLeft||(previousReviewLeft>60&&left<=60))&&
                       themeId==3&&audioReady&&!soundMuted&&soundVolume>0&&!roast_audio::capture.active();
  previousReviewLeft=left;
  if(now-diagnosed>=1000){diagnostics_sample(core);diagnosed=now;}
  rsp::running(core.running);
  rsp::allowPairing(core.meterPairingAllowed(now));
  if(core.count!=count){
   if(rsp::history)rsp::history[count]=rsp::sample(now,core.started);
   log_row(-1);
  }
  if(wasRunning&&!core.running)log_row(-2,true);
  bool send=now-sent>=300&&!core.panelLive(now);
  auto frame=core.packet(now);
  xSemaphoreGive(coreMutex);
  if(reviewCue)app_sound(2);
  if(send){uart_write_bytes(UART_NUM_1,frame.data(),frame.size());sent=now;}
  n=uart_read_bytes(UART_NUM_0,buf,sizeof buf,0);
  serial.feed(buf,n>0?n:0,[](const std::string&s){app_command(s,Source::Serial);});
  vTaskDelay(pdMS_TO_TICKS(10));
 }
}
static void settings_io(bool load){
 if(!load){xSemaphoreTake(coreMutex,portMAX_DELAY);bool busy=core.assist.calBusy();if(busy)saveRequested=true;xSemaphoreGive(coreMutex);if(busy)return;}
 nvs_handle_t n;if(nvs_open("cubean",load?NVS_READONLY:NVS_READWRITE,&n)!=ESP_OK){if(!load){xSemaphoreTake(coreMutex,portMAX_DELAY);core.assist.persistDirty=false;core.assist.persistFailed=true;core.notice="Cannot open settings storage; retry Save while idle";xSemaphoreGive(coreMutex);}return;}
 struct Settings {uint32_t version;int theme;float kp,ki,kd,sv,limit,slew;int brightness,step;bool fahrenheit,ror;};
 struct ExtraControl {ControlSettings settings;float preheatTarget=200;};
 ExtraControl extra;Settings v{};
 if(load){size_t z=sizeof v;if(nvs_get_blob(n,"settings",&v,&z)==ESP_OK&&z==sizeof v&&v.version==3&&v.brightness>=10&&v.brightness<=100&&v.step>=1&&v.step<=10&&v.theme>=0&&v.theme<4&&std::isfinite(v.kp)&&v.kp>=0&&v.kp<=100&&std::isfinite(v.ki)&&v.ki>=0&&v.ki<=100&&std::isfinite(v.kd)&&v.kd>=0&&v.kd<=100&&v.sv>0&&v.sv<=220&&v.limit>=1&&v.limit<=100&&v.slew>=1&&v.slew<=100){themeId=v.theme;brightness=v.brightness;controlStep=v.step;displayF=v.fahrenheit;showRor=v.ror;core.kp=v.kp;core.ki=v.ki;core.kd=v.kd;core.setpoint=v.sv;core.pidMax=v.limit;core.slew=v.slew;}}
 else {xSemaphoreTake(coreMutex,portMAX_DELAY);if(core.assist.calBusy()){saveRequested=true;xSemaphoreGive(coreMutex);nvs_close(n);return;}v={3,themeId,core.kp,core.ki,core.kd,core.setpoint,core.pidMax,core.slew,brightness,controlStep,displayF,showRor};extra={core.control,core.preheatTarget};int plan=core.warmup.preferredMinutes+(core.warmup.preferFast?16:0);xSemaphoreGive(coreMutex);bool ok=nvs_set_i32(n,"warmup_plan",plan)==ESP_OK&&nvs_set_blob(n,"control",&extra,sizeof extra)==ESP_OK&&nvs_set_blob(n,"settings",&v,sizeof v)==ESP_OK&&nvs_set_i32(n,"sound_vol",soundVolume)==ESP_OK&&nvs_set_i32(n,"sound_mute",soundMuted?1:0)==ESP_OK&&nvs_commit(n)==ESP_OK;xSemaphoreTake(coreMutex,portMAX_DELAY);core.notice=ok?"Settings saved (PID starts OFF)":"Settings save failed";xSemaphoreGive(coreMutex);}
 if(load){
  int32_t plan;
  if(nvs_get_i32(n,"warmup_plan",&plan)==ESP_OK&&plan>=0&&plan<32){
   core.warmup.preferFast=(plan&16)!=0;
   core.warmup.preferredMinutes=plan&15;
  }
 }
 if(load){size_t size=sizeof extra;if(nvs_get_blob(n,"control",&extra,&size)==ESP_OK&&size==sizeof extra&&extra.settings.valid()&&std::isfinite(extra.preheatTarget)&&extra.preheatTarget>=80&&extra.preheatTarget<=220){core.control=extra.settings;core.preheatTarget=extra.preheatTarget;}}
 if(load){int32_t vol=40,muted=0;nvs_get_i32(n,"sound_vol",&vol);nvs_get_i32(n,"sound_mute",&muted);soundVolume=std::clamp(int(vol),0,100);soundMuted=muted!=0;}
 // One versioned NVS blob is authoritative for assist settings/presets/profile.
 // No execution state is persisted; reboot always leaves every output OFF.
 auto a=std::make_unique<AssistPersist>();
 if(load){size_t z=sizeof *a;if(nvs_get_blob(n,"assist_v1",a.get(),&z)==ESP_OK&&z==sizeof *a&&a->valid()){core.assist.saved=*a;if(a->hasActive)a->active.install(core);if(a->hasProfile)core.assist.profileState=ProfileState::Staged;}}
 else {
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  if(core.assist.calBusy()){saveRequested=true;xSemaphoreGive(coreMutex);nvs_close(n);return;}
  *a=core.assist.saved;uint32_t revision=core.controlRevision;auto current=PidPreset::capture(core);
  if(a->hasActive){auto old=a->active;current.revision=old.revision;std::strcpy(current.name,old.name);if(current.control.kind==old.control.kind&&current.kp==old.kp&&current.ki==old.ki&&current.kd==old.kd&&current.limit==old.limit&&current.slew==old.slew&&current.control.b0==old.control.b0&&current.control.wc==old.control.wc&&current.control.wo==old.control.wo&&current.control.periodMs==old.control.periodMs&&std::memcmp(&current.control,&old.control,sizeof current.control)==0){current=old;}}
  a->active=current;a->hasActive=true;xSemaphoreGive(coreMutex);
  bool ok=a->valid()&&nvs_set_blob(n,"assist_v1",a.get(),sizeof *a)==ESP_OK&&nvs_commit(n)==ESP_OK;
  auto check=std::make_unique<AssistPersist>();size_t z=sizeof *check;ok=ok&&nvs_get_blob(n,"assist_v1",check.get(),&z)==ESP_OK&&z==sizeof *check&&std::memcmp(a.get(),check.get(),z)==0;
  xSemaphoreTake(coreMutex,portMAX_DELAY);if(core.controlRevision==revision){core.assist.persistDirty=false;if(ok)core.assist.saved=*a;}core.assist.persistFailed=!ok;if(ok)core.assist.savedRevision=revision;else core.notice="Settings not saved; retry Save while idle";xSemaphoreGive(coreMutex);
 }
 nvs_close(n);
}
static void history_scan(){
 std::vector<std::string> names;DIR*d=opendir(sdMount.c_str());if(d){while(auto*e=readdir(d)){std::string n=e->d_name;if(n.size()>5&&n.substr(n.size()-5)==".json"&&n.rfind("roast_",0)==0)names.push_back(n);}closedir(d);}
 std::sort(names.begin(),names.end());if(names.size()>100)names.erase(names.begin(),names.end()-100);
 xSemaphoreTake(coreMutex,portMAX_DELAY);historyFiles=std::move(names);xSemaphoreGive(coreMutex);
}
static void history_load(int index){
 std::string name;xSemaphoreTake(coreMutex,portMAX_DELAY);if(index>=0&&size_t(index)<historyFiles.size())name=historyFiles[index];xSemaphoreGive(coreMutex);if(name.empty())return;
 FILE*f=fopen((sdMount+"/"+name).c_str(),"rb");if(!f)return;
 fseek(f,0,SEEK_END);long len=ftell(f);rewind(f);if(len<=0||len>2000000){fclose(f);return;}std::string json(size_t(len),' ');bool ok=fread(json.data(),1,len,f)==size_t(len);fclose(f);
 cJSON*root=ok?cJSON_Parse(json.c_str()):nullptr;std::vector<Sample> samples;auto*rows=cJSON_GetObjectItem(root,"cubean_rows");
 if(cJSON_IsArray(rows)){int n=std::min(cJSON_GetArraySize(rows),4000);for(int i=0;i<n;i++){auto*r=cJSON_GetArrayItem(rows,i);auto*t=cJSON_GetArrayItem(r,0);auto*v=cJSON_GetArrayItem(r,1);if(cJSON_IsNumber(t)&&t->valuedouble>=0&&t->valuedouble<=3600&&cJSON_IsNumber(v))samples.push_back({uint32_t(t->valuedouble),float(v->valuedouble),NAN,uint8_t(cJSON_GetArraySize(r)>3?std::clamp(cJSON_GetArrayItem(r,3)->valuedouble,0.,100.):0),uint8_t(cJSON_GetArraySize(r)>4?std::clamp(cJSON_GetArrayItem(r,4)->valuedouble,0.,100.):0)});}}
 cJSON_Delete(root);xSemaphoreTake(coreMutex,portMAX_DELAY);if(!samples.empty()){referenceSamples=std::move(samples);referenceName=name;core.notice="Reference loaded - open Graph";}else core.notice="Invalid or empty roast file";xSemaphoreGive(coreMutex);
}
// Drain short batches between journal writes. Never wait on SD under coreMutex.
static void drain_audio(roast_audio::Writer& out){
 auto& rec=roast_audio::capture;
 for(unsigned i=0;i<=roast_audio::slots && out.opened();i++){
  roast_audio::Block block;
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  bool got=rec.pop(block);
  bool done=!got && rec.phase==roast_audio::Phase::Closing;
  auto marks=rec.marks;
  xSemaphoreGive(coreMutex);
  if(!got&&!done)break;
  const char *err=got?out.writeBlock(block):out.end(marks);
  if(err || done){
   if(got){
    xSemaphoreTake(coreMutex,portMAX_DELAY);
    rec.stop(app_now(),"WRITE_ERROR",err);marks=rec.marks;
    xSemaphoreGive(coreMutex);
    marks.error=err;out.end(marks);
   }
   xSemaphoreTake(coreMutex,portMAX_DELAY);rec.finish(err);xSemaphoreGive(coreMutex);
   break;
  }
  if(i>=63 && uxQueueMessagesWaiting(logQueue))break;
 }
}
static void start_audio(roast_audio::Writer& out,uint32_t session,const std::string& base,bool ready){
 auto& rec=roast_audio::capture;
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 bool wanted=rec.pending() && session==rec.marks.session;
 xSemaphoreGive(coreMutex);
 if(!wanted)return;
 uint64_t total=0,freeBytes=0;
 const char *err=!ready || esp_vfs_fat_info("/sdcard",&total,&freeBytes)!=ESP_OK?
    "SD card unavailable":out.begin(base,freeBytes);
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 if(err)rec.finish(err);
 else snprintf(rec.name,sizeof rec.name,"%s.wav",base.substr(base.rfind('/')+1).c_str());
 xSemaphoreGive(coreMutex);
}
static void storage_task(void*){
 roast_audio::Writer audio;
 bool ready=board_mount_sd();
 if(ready){
  FILE *examples=fopen("/sdcard/fc_model.txt","rb");
  roast_audio::profile.load(examples);
  if(examples)fclose(examples);
 }
 if(ready){
  auto loaded=crack::loadBook();
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  if(!crack::dirty)crack::book=loaded;
  xSemaphoreGive(coreMutex);
 }
 xSemaphoreTake(coreMutex,portMAX_DELAY);sdReady=ready;if(ready)sdMount="/sdcard";xSemaphoreGive(coreMutex);
 std::vector<std::string> previous;
 if(ready){
  history_scan();
  xSemaphoreTake(coreMutex,portMAX_DELAY);previous=historyFiles;xSemaphoreGive(coreMutex);
  storage_files("");
 }
 FILE *file=nullptr;uint32_t session=0;LogRow row;std::string base;std::vector<LogRow> rows;rows.reserve(4000);
 for(;;){
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  crack::Book pendingBook;
  bool persistFC=ready && crack::dirty && !core.running && !core.maintenance && !roast_audio::capture.pending();
  if(persistFC){pendingBook=crack::book;crack::dirty=false;}
  bool save=saveRequested||core.assist.persistDirty;saveRequested=false;
  // Defer changes to the saved BLE address until all outputs are idle.
  const bool meterSave=core.meterPairingAllowed(app_now())&&!core.assist.busy()&&!core.running&&
                       !core.heat&&!core.pid&&!core.fan&&!core.cooling&&!core.drum&&!core.armed;
  const bool scanHistory=!previous.empty() && !roast_audio::capture.pending() &&
       !core.running && !core.maintenance && !core.assist.calBusy() && !core.fault;
  xSemaphoreGive(coreMutex);
  if(persistFC){
   bool ok=crack::writeBook(pendingBook);
   xSemaphoreTake(coreMutex,portMAX_DELAY);
   crack::saveError=!ok;
   xSemaphoreGive(coreMutex);
  }
  if(save)settings_io(false);
  if(meterSave)rsp::saveMeterIfChanged();
  FileRequest req;
  if(xQueueReceive(filesQueue,&req,0)==pdTRUE&&ready)storage_files(req.name);
  int idx;if(xQueueReceive(historyQueue,&idx,0)==pdTRUE&&ready){if(idx<0)history_scan();else history_load(idx);}
  drain_audio(audio);
  if(xQueueReceive(logQueue,&row,pdMS_TO_TICKS(audio.opened()?32:scanHistory?20:100))!=pdTRUE){
   if(scanHistory){
    auto example=crack::readPast(sdMount+"/"+previous.back());
    previous.pop_back();
    xSemaphoreTake(coreMutex,portMAX_DELAY);crack::history.add(example);xSemaphoreGive(coreMutex);
   }
   continue;
  }
  if(!ready)continue;
  if(row.session!=session){
   if(file){fclose(file);file=nullptr;}rows.clear();
   char path[256];int fd=-1;
   for(int i=0;i<5&&fd<0;i++){snprintf(path,sizeof path,"%s/roast_%08lx",sdMount.c_str(),(unsigned long)esp_random());base=path;fd=open((base+".jsonl").c_str(),O_CREAT|O_EXCL|O_WRONLY,0666);}
   if(fd>=0){file=fdopen(fd,"w");if(!file)close(fd);}session=row.session;
   start_audio(audio,session,base,file!=nullptr);
  }
  bool bad=!file;
  if(file){
   // Journal is independently parseable per line, flushed for power-loss recovery.
   if(rows.size()<10000)rows.push_back(row);else bad=true;
   fprintf(file,"{\"sec\":%u,\"bt\":",unsigned(row.sec));if(std::isfinite(row.temp))number(file,row.temp);else fprintf(file,"null");
   fprintf(file,",\"heat\":%u,\"fan\":%u,\"drum\":%u,\"cool\":%s,\"event\":%d,\"beans\":",row.heat,row.fan,row.drum,row.cooling?"true":"false",row.event);jsonString(file,row.beans);fprintf(file,",\"notes\":");jsonString(file,row.notes);fprintf(file,",\"weight\":%.1f",row.weight);
   if(row.meter.valid()){fprintf(file,",\"roastSense\":");row.meter.print(file,row.sec);}
   fprintf(file,"}\n");
   if(ferror(file)||fflush(file)!=0||fsync(fileno(file))!=0)bad=true;
   if(row.end){xSemaphoreTake(coreMutex,portMAX_DELAY);bad=bad||sdFailed;xSemaphoreGive(coreMutex);}
   if(row.end||bad){diagnostics_note("Roast save started");if(fclose(file)!=0)bad=true;file=nullptr;
    if(!bad){FILE*out=fopen((base+".tmp").c_str(),"w");bool ok=out&&writeArtisan(out,rows);if(out){if(fflush(out)!=0||fsync(fileno(out))!=0)ok=false;if(fclose(out)!=0)ok=false;}if(ok)ok=rename((base+".tmp").c_str(),(base+".json").c_str())==0;bad=!ok;if(ok){history_scan();xSemaphoreTake(coreMutex,portMAX_DELAY);core.notice="Roast saved: Artisan JSON + recovery journal";xSemaphoreGive(coreMutex);}}
    diagnostics_note(bad?"Roast save failed":"Roast save completed");
   }
  }
  if(bad){xSemaphoreTake(coreMutex,portMAX_DELAY);sdFailed=true;roast_audio::capture.stop(app_now(),"SD_ERROR","SD journal failure");core.notice="SD write error - recording incomplete";xSemaphoreGive(coreMutex);}
 }
}
void boot_checkpoint(const char*label){
 // Preserve useful pre-panic measurements before the first periodic sample.
 xSemaphoreTake(coreMutex,portMAX_DELAY);diagnostics_sample(core);xSemaphoreGive(coreMutex);
 diagnostics_note(label);
}
void runtime_start(){
 diagnostics_note(esp_ptr_external_ram(core.samples.data())?"Graph: external RAM":"Graph: internal RAM");
 // Optional, aligned with the graph's bounded session array. A failed
 // allocation disables the meter without compromising roaster operation.
 rsp::history=new(std::nothrow) rsp::Reading[Core::MaxSamples];
 rsp::restoreMeter();
 core.trace.rows=new(std::nothrow) DecoderLog::Row[DecoderLog::Capacity];
 if(!core.trace.rows)diagnostics_note("Decoder log unavailable");
 coreMutex=xSemaphoreCreateMutex();snprintf(bootId,sizeof bootId,"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());core.controlEpoch=esp_random()|1;settings_io(true);app_brightness();filesQueue=xQueueCreate(3,sizeof(FileRequest));historyQueue=xQueueCreate(4,sizeof(int));logQueue=xQueueCreate(64,sizeof(LogRow));
 ESP_ERROR_CHECK(coreMutex&&logQueue&&filesQueue&&historyQueue?ESP_OK:ESP_ERR_NO_MEM);
 // Type-C CH340C is Artisan UART0. H1 GPIO33/34 is the roaster UART1.
 // GPIO49/50 belong to audio on VIEWE. No original-panel monitor is wired.
 uart_init(UART_NUM_0,board::artisanTx,board::artisanRx,board::artisanBaud);
 uart_init(UART_NUM_1,board::roasterTx,board::roasterRx,board::roasterBaud);
 ESP_ERROR_CHECK(xTaskCreate(control_task,"cubean",6144,nullptr,8,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
 ESP_ERROR_CHECK(xTaskCreate(storage_task,"roast_json",12288,nullptr,2,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
}
