#include "app.hpp"
#include "probe_log.hpp"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "freertos/task.h"
#include <fcntl.h>
#include <unistd.h>
#include <new>

namespace probe {
State state;
Row *rows=nullptr;
static Packet latest;
// Keep the 1 Hz paired log intact. During an idle test only, buffer each
// accepted UART packet for a separate optional SD trace. The caller of
// observe() holds the same coreMutex as the consumer's Guard.
struct TraceEntry {
 Packet packet;
 float applied;
 bool confirmed,guarded;
 uint32_t lost;
};
struct TraceQueue {
 static constexpr unsigned Size=24;
 TraceEntry q[Size];
 unsigned head=0,count=0;
 uint32_t lost=0;
 bool active=false;
 void start(){head=count=lost=0;active=true;}
 void push(const Packet&pkt,const cubean::Decoder&dec){
  if(!active)return;
  if(count==Size){++lost;return;}
  q[(head+count)%Size]={pkt,dec.applied,dec.fam,dec.guarded,lost};
  ++count;
 }
 bool pop(TraceEntry&out){
  if(!count)return false;
  out=q[head];head=(head+1)%Size;--count;return true;
 }
};
static TraceQueue trace;

struct Guard {
 Guard(){xSemaphoreTake(coreMutex,portMAX_DELAY);}
 ~Guard(){xSemaphoreGive(coreMutex);}
};
// Called for an already checksum-validated RX frame, immediately after Core::receive.
// Only copy the state here. All conversion, file and SPI work runs elsewhere.
void observe(const uint8_t *p,uint64_t now){
 if(!state.active||state.stopping)return;
 latest.at=now;latest.seq=core.validPackets;latest.bt=core.temp;
 latest.family=core.decoder.usedHigh;latest.requestHigh=core.decoder.high;
 latest.panel=core.panelLive(now);std::memcpy(latest.frame,p,11);
 trace.push(latest,core.decoder);
}
namespace {
// VIEWE PLCM-UES31S043H800V480C-U, H1 pins 11, 13, 15, 16. Leave CN3 open.
// Only the TX sides of the two onboard transceivers are driven.
struct Spi {
 uint64_t shotAt=0;
 Packet before;
 static constexpr gpio_num_t CS=GPIO_NUM_35,DI=GPIO_NUM_53,CLK=GPIO_NUM_55,DO=GPIO_NUM_56;
 static void wait(unsigned ms){vTaskDelay(pdMS_TO_TICKS(ms)+1);}
 static void pause(){esp_rom_delay_us(3);}
 bool begin(){
  for(auto pin:{CS,DI,CLK}){
   if(gpio_reset_pin(pin)!=ESP_OK||gpio_set_level(pin,1)!=ESP_OK||
      gpio_set_direction(pin,GPIO_MODE_OUTPUT)!=ESP_OK)return false;
  }
  return gpio_reset_pin(DO)==ESP_OK&&gpio_set_direction(DO,GPIO_MODE_INPUT)==ESP_OK&&
         gpio_set_pull_mode(DO,GPIO_PULLDOWN_ONLY)==ESP_OK;
 }
 void release(){
  gpio_set_level(CS,1);
  for(auto pin:{CS,DI,CLK,DO})gpio_reset_pin(pin);
 }
 uint8_t transfer(uint8_t out){
  uint8_t in=0;
  for(int bit=7;bit>=0;--bit){
   gpio_set_level(CLK,0);gpio_set_level(DI,(out>>bit)&1);pause();
   gpio_set_level(CLK,1);pause();in=uint8_t((in<<1)|gpio_get_level(DO));
  }
  return in;
 }
 void select(){gpio_set_level(CS,0);pause();}
 void deselect(){pause();gpio_set_level(CS,1);gpio_set_level(DI,1);pause();}
 void write8(uint8_t addr,uint8_t value){
  select();transfer(addr|0x80);transfer(value);deselect();
  if(addr==0&&(value&0x20)){
   // The MAX31865 samples on the rising edge of CS. Timestamp immediately,
   // then snapshot RX with CS high. SPI never runs while holding this lock.
   shotAt=app_now();
   Guard lock;before=latest;
  }
 }
 uint8_t read8(uint8_t addr){
  select();transfer(addr&0x7f);auto a=transfer(0xff);deselect();return a;
 }
 uint16_t read16(uint8_t addr){
  select();transfer(addr&0x7f);uint16_t a=transfer(0xff);a=(a<<8)|transfer(0xff);deselect();return a;
 }
};
bool idle(){
 return !core.maintenance&&core.canIdle()&&!core.armed&&!core.preheating&&!core.panelLive(app_now());
}
bool proceed(){
 Guard lock;
 if(state.stopping)return false;
 if(!idle()){state.message="Ended - controller left idle";state.stopping=true;return false;}
 return true;
}
bool closeCsv(FILE*& f){
 if(!f)return true;
 bool ok=fflush(f)==0&&fsync(fileno(f))==0;
 if(fclose(f))ok=false;
 f=nullptr;return ok;
}
FILE *openCsv(const char *name,const char *header=Header){
 char path[80];std::snprintf(path,sizeof path,"/sdcard/%s",name);
 int fd=open(path,O_WRONLY|O_CREAT|O_EXCL,0666);
 if(fd<0)return nullptr;
 FILE *f=fdopen(fd,"w");
 if(!f){close(fd);return nullptr;}
 if(fprintf(f,"%s\n",header)<0||fflush(f)){closeCsv(f);return nullptr;}
 return f;
}
constexpr const char *TraceHeader="elapsed_ms,rx_ms,rx_seq,packet_hex,ntc_raw,atom_family,confirmed_family,next_request,atom_curve_C,transfer_C,guarded,ntc_C,queue_drops";
bool traceLine(FILE*f,const TraceEntry&e,uint64_t start){
 const auto&p=e.packet;
 char hex[33],curve[24]{},bt[24]{};
 for(int i=0;i<11;i++)std::snprintf(hex+3*i,4,i==10?"%02X":"%02X ",unsigned(p.frame[i]));
 if(std::isfinite(p.bt)){
  std::snprintf(bt,sizeof bt,"%.4f",double(p.bt));
  Row r;r.ntc=p;r.rx=Code::Good;
  if(!p.panel)std::snprintf(curve,sizeof curve,"%.4f",double(r.curve()));
 }
 const auto tag=[](bool h){return h?"high":"low";};
 return std::fprintf(f,"%llu,%llu,%lu,%s,%u,%s,%s,%s,%s,%.4f,%d,%s,%lu\n",
    (unsigned long long)(p.at>=start?p.at-start:0),(unsigned long long)p.at,
    (unsigned long)p.seq,hex,p.raw(),p.panel?"panel":tag(p.family),
    tag(e.confirmed),tag(p.requestHigh),curve,double(e.applied),
    int(e.guarded),bt,(unsigned long)e.lost)>0;
}
void drainTrace(FILE*&f,uint64_t start){
 // Bound the work even if a cable produces a flood of valid frames.
 for(unsigned i=0;f && i<TraceQueue::Size;i++){
  TraceEntry e;
  {Guard lock;if(!trace.pop(e))break;}
  if(!traceLine(f,e,start)){
   closeCsv(f);Guard lock;trace.active=false;break;
  }
 }
}
void run(){
 State meta;
 bool sd;
 {
  Guard lock;meta=state;sd=sdReady;
 }
 if(!proceed())return;
 Spi bus;
 if(!bus.begin()){
  bus.release();
  Guard lock;state.message="GPIO setup failed";return;
 }
 FILE *file=sd?openCsv(meta.file):nullptr;
 char traceFile[52];
 std::snprintf(traceFile,sizeof traceFile,"range_%s_%u.csv",app_boot_id(),meta.run);
 FILE *detail=file?openCsv(traceFile,TraceHeader):nullptr;
 {
  Guard lock;
  state.storage=file?Storage::Writing:sd?Storage::Error:Storage::Memory;
  if(!state.stopping)state.message="Recording";
 }
 uint32_t prior=0;
 for(unsigned i=0;i<Capacity&&proceed();++i){
  uint64_t begin=app_now();
  bus.shotAt=0;
  auto pt=readMax(bus,meta.cfg);
  Row sample;
  Packet pkt;
  uint64_t now;
  {
   Guard lock;
   now=app_now();pkt=latest;
  }
  if(!proceed())break;
  if(now-begin>350&&pt.status==Code::Good){pt.status=Code::Slow;pt.c=NAN;}
  sample=atShot(bus.before,pkt,pt,now,bus.shotAt,prior);prior=sample.ntc.seq;
  // Published rows stay immutable until a subsequent local start. The web
  // handler only reads indices strictly below the published total.
  new(rows+i) Row(sample);
  rows[i].steady=sample.steady=stable(rows,i+1);
  {
   Guard lock;state.last=sample;state.total=i+1;
   if(!state.stopping&&state.wizard.sample(now,i+1,sample.pt.c,sample.ntc.bt,sample.paired(),sample.steady))app_sound(2,true);
   if(sample.paired()){++state.pairs;state.sum+=sample.delta();}
  }
  if(file){
   char line[LineSize];
   if(!csv(line,i,sample,meta,app_boot_id())||fputs(line,file)<0||fflush(file)||
      ((i%5==0)&&fsync(fileno(file)))){
    closeCsv(file);Guard lock;state.storage=Storage::Error;
   }
  }
  if(detail){
   if(file)drainTrace(detail,meta.started);
   if(!file || (detail && fflush(detail))){
    if(detail)closeCsv(detail);
    Guard lock;trace.active=false;
   }
  }
  if(i+1==Capacity){Guard lock;state.message="Complete - 14400 rows";break;}
  while(proceed()){
   uint64_t t=app_now();
   if(t>=begin+1000)break;
   Spi::wait(unsigned(std::min<uint64_t>(100,begin+1000-t)));
  }
 }
 bus.release();
 {Guard lock;trace.active=false;}
 drainTrace(detail,meta.started);
 if(detail)closeCsv(detail);
 if(file){
  bool ok=closeCsv(file);Guard lock;state.storage=ok?Storage::Saved:Storage::Error;
 }
}
void worker(void*){
 run();
 {
  Guard lock;
  trace.active=false;state.active=false;state.stopping=false;
 }
 vTaskDelete(nullptr);
}
}
bool start(Config cfg,bool confirmed,bool replace){
 if(state.active)return false;
 if(!confirmed||!cfg.valid()){state.message="Check CN3 and probe settings";return false;}
 if(!idle()){state.message="Need idle Standalone and all outputs off";return false;}
 if(state.total&&!replace){state.message="Save CSV first. Tap Replace log to start again.";return false;}
 if(!rows)rows=static_cast<Row*>(heap_caps_malloc(Capacity*sizeof(Row),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
 if(!rows){state.message="Insufficient PSRAM";return false;}
 // Caller holds coreMutex. A new worker must take it before inspecting state.
 if(xTaskCreate(worker,"probe_log",6144,nullptr,2,nullptr)!=pdPASS){
  state.message="Cannot start task - memory low";return false;
 }
 unsigned run=state.run+1;
 state=State{};state.started=app_now();state.run=run;state.active=true;
 state.message="Starting";state.cfg=cfg;latest=Packet{};trace.start();
 std::snprintf(state.file,sizeof state.file,"probe_%s_%u.csv",app_boot_id(),run);
 return true;
}
void stop(){
 if(!state.active||state.stopping)return;
 state.stopping=true;state.message="Stopped";
}
}
