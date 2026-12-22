#include "app.hpp"
#include "crack_monitor.hpp"
#include "crack_gauge.hpp"
#include "crack_web.hpp"
#include "roast_audio.hpp"
#include "probe_log.hpp"
namespace probe {
State state;
bool start(Config c,bool confirmed,bool replace){
 if(!confirmed||!c.valid()||(state.total&&!replace))return false;
 state.active=true;state.message="Recording";state.cfg=c;state.last.rx=Code::Good;
 state.last.ntc.seq=196;state.last.ntc.frame[2]=14;state.last.ntc.frame[3]=3;
 state.last.ntc.bt=24.31f;state.last.pt.c=23.95f;state.last.pt.ohms=109.33f;
 state.last.pt.status=Code::Good;state.last.tick=app_now();
 state.last.steady=true;state.pairs=58;state.total=60;state.storage=Storage::Writing;
 strcpy(state.file,"probe_0123456789ABCDEF_1.csv");return true;
}
void stop(){state.active=false;state.message="Stopped";state.storage=Storage::Saved;}
}
#include "roastsense.hpp"
namespace rsp {
Reading graph[3601];Reading* history=graph;
View testMeter;
View view(uint64_t){return testMeter;}
void action(Action a){
 switch(a){
 case Action::Find:testMeter={};testMeter.canLink=true;testMeter.choices=1;testMeter.canDisconnect=true;testMeter.message="Select your meter by Bluetooth address.";break;
 case Action::Link:testMeter={};testMeter.canTest=true;testMeter.canDisconnect=true;
  testMeter.remembered=true;testMeter.savePending=true;testMeter.message="Connected. Recording starts at CHARGE.";
  strcpy(testMeter.device,"A2:4F:21:06:10:D3");break;
 case Action::Disconnect:testMeter={};testMeter.canFind=true;break;
 case Action::Test:testMeter.testing=true;testMeter.reading={683,12,1,127,37,4210};break;
 case Action::End:testMeter.testing=false;testMeter.reading={};break;
 default:break;
 }
}
}
#include "lvgl.h"
#include "orientation.hpp"
#include "orientation_storage.hpp"
#include <fstream>
#include <cassert>
cubean::Core core;SemaphoreHandle_t coreMutex=0;bool sdReady=true,sdFailed=false;
bool displayF=false,showRor=true;int brightness=60,controlStep=5;void app_brightness(){}
std::string audioStatus="Codec open; audio not yet verified";
int soundVolume=40;bool soundMuted=false,audioReady=true;int soundTests=0;void app_sound(int,bool){++soundTests;}
int themeId=2;std::vector<std::string> historyFiles;std::vector<cubean::Sample> referenceSamples;std::string referenceName;
void app_save_settings(){} void app_history(int){}
std::vector<roast_files::Entry> storedFiles;
std::string chosenFile;
void app_files(const char *name){chosenFile=name;}
std::string app_diagnostics_text(){return "This boot: Task watchdog\nUptime: 2 min 00 sec  |  Firmware 0.5.2\nInternal RAM: 90000 bytes free; minimum 80000\nLargest internal block: 60000 bytes\n\nLast unexpected reset: Task watchdog\nRecent action before that reset: COOL;0\nReport saved: Yes\n\nWeb Update > Download restart report\nA report identifies reset type; it does not prove its cause.";}
static uint64_t now=600000;
uint64_t app_now(){return now;}
const char* app_boot_id(){return "face0123456789ff";}
std::string app_command(const std::string&s,cubean::Source src,uint32_t epoch,uint32_t revision){
 if(s.rfind("FC_ACCEPT;",0)==0||s.rfind("FC_REJECT;",0)==0)
  return crack::respond(crack::panel,core,s.rfind("FC_ACCEPT;",0)==0,s.substr(10),app_boot_id(),epoch,revision,now,src);
 return core.command(s,src,now);
}
void app_select(cubean::Source src){core.select(src,now);}
using cubean::PanelOrientation;
static PanelOrientation panel;
alignas(64) static uint8_t fb0[PanelOrientation::bytes],fb1[sizeof fb0],canvas[sizeof fb0];
static uint8_t *framebuffer=fb0;
static lv_point_t point;
static bool down=false,verifyFrames=false,allocationFailure=false;
bool board_flipped(){return panel.flipped();}
bool board_flip(bool flip){
 if(flip&&allocationFailure)return false;
 panel.set(flip,canvas);
 return true;
}
bool board_save_orientation(){return cubean::saveOrientation(panel.flipped());}
static void flush(lv_display_t*d,const lv_area_t*,uint8_t*p){
 if(lv_display_flush_is_last(d)){
  assert(p==(framebuffer==fb0?fb1:fb0));
  if(panel.flipped()&&verifyFrames){
   for(int i=0;i<800*480;++i)assert(!memcmp(canvas+3*i,p+3*(800*480-1-i),3));
  }
  framebuffer=p;
 }
 lv_display_flush_ready(d);
}
static lv_obj_t* find_text(lv_obj_t*p,const char*s){if(lv_obj_check_type(p,&lv_label_class)&&strcmp(lv_label_get_text(p),s)==0)return lv_obj_get_parent(p);for(uint32_t i=0;i<lv_obj_get_child_count(p);i++){auto*r=find_text(lv_obj_get_child(p,i),s);if(r)return r;}return nullptr;}
int main(int argc,char**argv){
 if(argc>1)themeId=std::atoi(argv[1]);
 lv_init();auto*d=lv_display_create(800,480);
 lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB888);
 lv_display_set_buffers(d,fb1,fb0,sizeof fb1,LV_DISPLAY_RENDER_MODE_DIRECT);
 auto*pointer=lv_indev_create();lv_indev_set_type(pointer,LV_INDEV_TYPE_POINTER);
 lv_indev_set_read_cb(pointer,[](lv_indev_t*,lv_indev_data_t*data){
  if(down){
   uint16_t x=point.x,y=point.y;
   panel.mapPoints(&x,&y,1);
   data->point={x,y};
  }
  data->state=down?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
 });
 panel.attach(d,pointer,fb0,fb1,flush);
 int page=argc>2?std::atoi(argv[2]):1;
 verifyFrames=page==23||page==24;
 if(argc>3&&std::atoi(argv[3])==180)simulatedFlash::saved=1;
 board_flip(cubean::loadOrientation());
 core.running=true;core.started=0;core.temp=204.6;core.lastRx=now;core.ror=6.2;core.heat=55;core.fan=70;core.drum=2;core.session=1;
 core.events={0,240,510,-1,-1,-1};core.eventTemps={196.4,160,191.4,NAN,NAN,NAN};core.notice="Recording roast - first crack marked";
 for(int sec=1;sec<=600;sec++){
  float t=sec<60?190-1.6f*sec:94+121*(1-std::exp(-(sec-60)/240.f));
  float r=sec<60?-96:121.f/240.f*60*std::exp(-(sec-60)/240.f);
  core.samples[core.count++]={uint32_t(sec),t,r,55,70};
 }
 if(page==30||page==31){
  auto& m=rsp::testMeter;m.canDisconnect=true;m.state="live";m.message="Recording with the roast";
  strcpy(m.device,"A2:4F:21:06:10:D3");m.reading={683,12,1,127,37,6000};
  for(int i=0;i<600;++i)if(i<440||i>470)rsp::history[i].ag10=uint16_t(1510-i*1.38);
 }
 ui_start();
 auto click=[](const char*label){
  // Page changes complete on the next UI service tick after event dispatch.
  lv_tick_inc(20);lv_timer_handler();
  auto*b=find_text(lv_layer_top(),label);if(!b)b=find_text(lv_screen_active(),label);if(!b)fprintf(stderr,"Missing label: %s\n",label);assert(b);
  lv_obj_send_event(b,LV_EVENT_CLICKED,nullptr);lv_tick_inc(20);lv_timer_handler();
 };
 if(page==21){core.stop();core.temp=25;core.lastRx=now;core.notice="Ready";}
 if(page>=57&&page<=59){
  core.temp=199.8f;core.lastRx=now;core.obs[0].value.bt=199.7f;core.obs[1].value.bt=194.3f;
  click("Settings");click("Display options");click("BT: Corrected");assert(core.btMode==2);
  if(page==58)click("Roast");
  if(page==59){click("BT: PT100 calibrated");assert(core.btMode==0);click("BT: Original");assert(core.btMode==1);}
 }else if(page==52||page==53){
  auto tick=[](){lv_tick_inc(300);lv_timer_handler();};
  core.events[cubean::FCs]=-1;core.notice="Recording roast";
  auto& panel=crack::panel;panel.toggle();
  crack::Reading r;r.updated=now;r.first=594000;r.alert=599800;r.ready=true;
  const auto before=core.packet(now);const auto revision=core.controlRevision;
  panel.publish(panel.request(core,now),r,0,core,now);tick();
  assert(find_text(lv_layer_top(),"First crack\ndetected?"));
  assert(find_text(lv_layer_top(),"Tap FC START to mark it\nand start development timing."));
  assert(core.packet(now)==before&&core.controlRevision==revision&&core.events[cubean::FCs]<0);
  click("Dismiss");tick();assert(!panel.suggested(core,now)&&!find_text(lv_layer_top(),"Mark FC START"));
  panel.publish(panel.request(core,now),r,0,core,now);tick();
  // A replaced alert cannot be confirmed by a stale card before its next paint.
  panel.clear();click("Mark FC START");tick();assert(core.events[cubean::FCs]<0);
  panel.publish(panel.request(core,now),r,0,core,now);tick();
  core.lastRx=now-5000;tick();assert(!find_text(lv_layer_top(),"Mark FC START"));
  core.lastRx=now;tick();assert(find_text(lv_layer_top(),"Mark FC START"));
  if(page==53){click("Settings");click("Sound");tick();assert(find_text(lv_layer_top(),"Mark FC START"));}
  auto* card=lv_obj_get_parent(find_text(lv_layer_top(),"Mark FC START"));
  lv_area_t bounds;lv_obj_get_coords(card,&bounds);
  assert(bounds.x1>=0&&bounds.y1>=54&&bounds.x2<560&&bounds.y2<400);
 }else if(page==51){
  core.events[cubean::FCs]=-1;core.beans="Antigua";core.weight=180;
  core.temp=187;core.ror=8;core.notice="Recording roast";
  for(auto t:{192.f,193.f,194.f})crack::history.add(crack::Example::make("Antigua",180,t));
  auto& panel=crack::panel;panel.toggle();
  crack::Reading r;r.updated=now;r.ready=true;r.lastPop=now;r.pops=2;r.contrast=5;
  panel.publish(panel.request(core,now),r,0,core,now);
  lv_tick_inc(300);lv_timer_handler();
  assert(find_text(lv_screen_active(),"FC in ~0:45"));
  assert(find_text(lv_screen_active(),"FC  85%"));
 }else if(page==49||page==50){
  using namespace roast_audio;
  auto tick=[](){lv_tick_inc(300);lv_timer_handler();};
  core.stop();core.running=false;core.events.fill(-1);core.notice="Ready";
  const auto before=core.packet(now);
  click("Settings");click("Sound");click("Roast audio");tick();
  sdReady=false;tick();
  assert(lv_obj_has_state(find_text(lv_screen_active(),"Record next roast"),LV_STATE_DISABLED));
  sdReady=true;tick();
  click("Record next roast");tick();
  assert(capture.phase==Phase::Armed && crack::panel.enabled && find_text(lv_screen_active(),"ARM | INFO"));
  click("Cancel recording");tick();
  assert(capture.phase==Phase::Off && core.packet(now)==before);
  if(page==50){
   click("Record next roast");tick();
   assert(core.mark(cubean::Charge,now));capture.observe(core,now);tick();
   assert(capture.active()&&find_text(lv_screen_active(),"REC | INFO"));
   click("Stop recording");tick();
   assert(core.running && capture.phase==Phase::Closing && !core.heat && !core.cooling);
  }
 }else if(page==47||page==48){
  auto& panel=crack::panel;
  auto tick=[](){lv_tick_inc(300);lv_timer_handler();};
  core.events[cubean::FCs]=-1;
  core.notice="Recording roast";
  if(page==48){
   core.stop();core.running=false;core.events.fill(-1);core.notice="Ready";
  }
  click("Settings");click("Sound");tick();
  click("Crack assist: OFF");tick();
  assert(panel.enabled&&find_text(lv_screen_active(),"Crack assist: ON"));
  if(page==48){
   click("Check mic (10 s)");tick();
   auto req=panel.request(core,now);
   assert(req.mode==crack::Mode::Check);
   crack::Reading r;r.updated=now;r.level=-31;r.ready=true;
   panel.publish(req,r,0,core,now);tick();
   assert(find_text(lv_screen_active(),"End mic check"));
  }else{
   const auto before=core.packet(now);
   auto revision=core.controlRevision;
   auto req=panel.request(core,now);
   assert(req.mode==crack::Mode::Roast);
   crack::Reading r;r.updated=now;r.first=594000;r.alert=599800;r.ready=true;
   panel.publish(req,r,0,core,now);tick();
   click("Dismiss and reset");tick();
   assert(!panel.suggested(core,now));
   panel.publish(req,r,0,core,now);
   assert(!panel.suggested(core,now));
   panel.publish(panel.request(core,now),r,0,core,now);
   click("Roast");tick();
   assert(find_text(lv_screen_active(),"FC START\n? 09:54"));
   assert(core.packet(now)==before&&core.controlRevision==revision&&core.events[cubean::FCs]==-1);
  }
 }else if(page>=54&&page<=56){
  core.stop();core.running=false;core.notice="Ready";core.temp=81.12f;
  click("Settings");click("Diagnostics");click("Probe log");click("Wizard: Off");
  if(page!=54){
   click("Confirm CN3 disconnected");click("Start log");
   auto &s=probe::state;assert(s.active&&s.wizard.plan==1);
   s.last.ntc.bt=81.12f;s.last.pt.c=80.03f;s.last.pt.ohms=130.91f;
   s.last.ntc.frame[2]=14;s.last.ntc.frame[3]=204;
   s.total=s.pairs=page==55?534:601;
   for(unsigned j=1;j<=s.total;++j)s.wizard.sample(j*1000,j,80.03,81.12,true,j>=451);
   assert(s.wizard.ready()==(page==56));lv_tick_inc(330);lv_timer_handler();
  }
  assert(!core.running&&!core.heat&&!core.fan&&!core.pid);
 }else if(page>=43&&page<=46){
  core.stop();core.running=false;core.notice="Ready";core.temp=24.31f;
  click("Settings");click("Diagnostics");click("Probe log");
  click("Start log");assert(!probe::state.active);
  if(page>=44){
   click("Confirm CN3 disconnected");click("Start log");assert(probe::state.active);
   if(page==45){
    click("Stop log");assert(!probe::state.active);click("Confirm CN3 disconnected");
    click("Start log");assert(!probe::state.active);assert(find_text(lv_screen_active(),"Replace log"));
    click("Replace log");assert(probe::state.active);click("Stop log");
   }
   if(page==46){
    probe::state.last.pt=probe::Reference{};probe::state.last.steady=false;
    lv_tick_inc(330);lv_timer_handler();
   }
  }
  assert(!core.running&&!core.heat&&!core.fan&&!core.drum&&!core.pid&&!core.cooling);
 }else if(page==42){
  auto &a=core.assist;auto &x=a.arc;
  x.bt15=206.1f;x.bt30=207.3f;x.ror30=5.6f;x.target30=206.1f;x.loaded=true;
  x.mode=cubean::Arc::Hybrid;x.model.dual=true;x.heatDelta=-2;x.fanDelta=0;
  x.reason="Predictive profile trim";
  a.profileState=cubean::ProfileState::Running;a.message="ARC heat + fan | Manual changes pause";
  a.saved.hasProfile=true;strcpy(a.saved.profile.name,"Antigua 200 g (simulated)");
  click("Settings");click("Roast Assist");
 }
 else if(page==37){
  core.stop();core.running=false;core.events.fill(-1);core.temp=29;core.lastRx=now;
  click("Roast");click("PREHEAT");click("Edit heat ceiling");
  auto findEntry=[&](auto&&self,lv_obj_t*o)->lv_obj_t*{if(lv_obj_check_type(o,&lv_textarea_class))return o;for(uint32_t i=0;i<lv_obj_get_child_count(o);i++){auto*r=self(self,lv_obj_get_child(o,i));if(r)return r;}return nullptr;};
  auto*input=findEntry(findEntry,lv_screen_active());assert(input);lv_textarea_set_text(input,"80");
  click("Apply & save");assert(core.pidMax==80&&!core.heat&&!core.pid&&find_text(lv_screen_active(),"Start / update preheat"));
 }
 else if(page==35||page==36){
  click("Connect");click("HiBean BLE");click("Roast");assert(core.owner==cubean::Source::Ble&&core.heat==55);
  click("STOP + COOL");assert(core.cooling&&core.running);
  click("NEW ROAST");
  if(page==36){
   click("Confirm new roast");assert(!core.running&&!core.heat&&!core.count&&core.cooling);
   click("Finish cooling / COOL off");assert(!core.cooling&&!core.heat);
   click("+");click("200 C");click("Start / update preheat");
   assert(core.preheating&&core.warmup.minutes==4&&core.warmup.fast);
   core.temp=200;core.lastRx=now;core.tick(now);
   now+=16000;core.lastRx=now;core.tick(now);assert(core.preheatReady);
  }
 }
 else if(page==30)click("Roast");
 else if(page==31){click("Connect");click("RoastSense");assert(find_text(lv_screen_active(),"68.3"));}
 else if(page==33||page==34){
  core.running=false;core.stop(false);core.owner=cubean::Source::Local;core.fault=false;sdReady=true;
  storedFiles={{"roast_ref_Antigua_La_Folie_200g.json",24281},{"another.json",20}};
  click("Connect");click("Roast Files");click("Next");click("Load overlay");
  assert(chosenFile=="another.json");
  click("Previous");click("Load overlay");assert(chosenFile==storedFiles[0].name);
  click("Refresh");assert(chosenFile.empty()&&!core.heat&&!core.running&&historyFiles.empty());
  if(page==34)click("Back to Connect");
 }
 else if(page>=38&&page<=41){
  auto&m=rsp::testMeter;
  m.canFind=true;
  if(page==38){
   core.running=false;core.stop(false);core.temp=156;core.pidMax=80;
   assert(core.command("PREHEAT;200;80;3",cubean::Source::Local,now).empty());
   now+=2000;core.lastRx=now;core.tick(now);
   assert(core.heat&&core.pid&&core.preheating);
  }else{
   core.select(cubean::Source::Ble,now);
   assert(core.command("OT1;60",cubean::Source::Ble,now).empty());
   assert(core.bleHeating&&core.running&&core.heat==60);
  }
  if(page==40){
   m.state="lost";m.message="Saved meter not found. Check power and other apps.";
   m.reconnecting=m.remembered=m.canDisconnect=true;m.retrySeconds=60;
  }
  if(page==41)core.maintenance=true;
  auto packet=core.packet(now);auto rev=core.controlRevision;auto owner=core.owner;
  auto epoch=core.controlEpoch;auto started=core.started;auto samples=core.count;auto session=core.session;
  click("Connect");click("RoastSense");
  auto enabled=[&](const char*label){
   auto*b=find_text(lv_screen_active(),label);assert(b);return !lv_obj_has_state(b,LV_STATE_DISABLED);
  };
  assert(enabled("Find meter")==!core.maintenance);
  if(page==41){
   click("Find meter");assert(!m.canLink&&!enabled("Connect meter"));
  }else if(page==40){
   assert(enabled("Stop retry"));assert(find_text(lv_screen_active(),"Saved meter not found. Check power and other apps. Retry in 60 s"));
  }else{
   click("Find meter");assert(m.canLink&&enabled("Connect meter"));
   click("Connect meter");assert(m.remembered&&enabled("Disconnect"));
   assert(enabled("Live check")==!core.running);
   click("Live check");assert(m.testing==!core.running);
   if(page==38)click("End check");
   else{
    m.state="live";m.message="Recording with the roast";m.reading={683,12,1,127,37,4210};
    lv_tick_inc(300);lv_timer_handler();
    assert(find_text(lv_screen_active(),"68.3")&&core.bleHeating);
   }
  }
  assert(core.packet(now)==packet&&core.controlRevision==rev&&core.owner==owner&&core.controlEpoch==epoch);
  assert(core.started==started&&core.count==samples&&core.session==session&&core.running==(page!=38));
 }
 else if(page==32){
  core.running=false;core.stop(false);core.owner=cubean::Source::Local;core.fault=false;rsp::testMeter.canFind=true;
  click("Connect");click("RoastSense");click("Find meter");click("Connect meter");click("Live check");
  assert(find_text(lv_screen_active(),"68.3")&&!core.running&&!core.heat);
  click("End check");assert(!find_text(lv_screen_active(),"68.3"));click("Back to Connect");
 }else if(page>=0&&page<5){const char*names[]={"Details","Roast","History","Connect","Settings"};click(names[page]);}
 else if(page==10){auto*b=find_text(lv_screen_active(),"INFO");assert(b);lv_obj_send_event(b,LV_EVENT_PRESSED,nullptr);}
 else {core.running=false;click("Settings");if(page==5)click("Batch details");else if(page==7){click("Diagnostics");click("RX packets");}else if(page==9)click("Advanced PID / ADRC");else if(page==11)click("Sound");else if(page==12){core.heat=core.fan=0;core.pidMax=80;core.notice="Ready";click("Roast");click("PREHEAT");}else if(page==13){click("Advanced PID / ADRC");click("ADRC");}else if(page==14){click("Advanced PID / ADRC");click("Limits / target");}else if(page==15){click("Advanced PID / ADRC");click("ADRC");click("ADRC process gain b0\n0");}else if(page==16){click("Advanced PID / ADRC");click("Preheat");}else if(page==17){click("Diagnostics");}else if(page==18){core.stop();click("Roast Assist");}else if(page==19){core.stop();click("Roast Assist");click("Calibration");}else if(page==20){core.stop();click("Roast Assist");click("PID presets");}else if(page==21){core.stop();click("Roast Assist");click("Calibration");click("Review and start test");}else if(page==22){core.stop();click("Roast Assist");click("Calibration");click("Heat step percent\n30");}
 else if(page==29){
  core.stop();core.temp=25;core.lastRx=now;click("Roast Assist");click("Calibration");
  auto edit=[&](const char*field,const char*bad,const char*good){
   click(field);
   auto input=[&](auto&&self,lv_obj_t*obj)->lv_obj_t*{
    if(lv_obj_check_type(obj,&lv_textarea_class))return obj;
    for(uint32_t i=0;i<lv_obj_get_child_count(obj);i++)if(auto *r=self(self,lv_obj_get_child(obj,i)))return r;
    return nullptr;
   };
   auto *box=input(input,lv_screen_active());assert(box);
   lv_textarea_set_text(box,bad);click("Apply & save");
   assert(input(input,lv_screen_active())==box&&!core.assist.busy()&&!core.heat);
   lv_textarea_set_text(box,good);click("Apply & save");
   assert(find_text(lv_screen_active(),"Review and start test"));
  };
  edit("Step seconds\n600","601","600");
  edit("Heat step percent\n30","41","30");
  edit("Verification target C\n90","126","90");
  edit("Total time limit seconds\n4200","4109","4110");
  edit("Total time limit seconds\n4110","4801","4800");
  click("Review and start test");
  assert(!core.heat&&!core.assist.calBusy());
 }else if(page>=25&&page<=28){
  core.stop();core.temp=25;core.lastRx=now;core.notice="Ready";click("Roast Assist");click("Calibration");
  click("Review and start test");
  assert(find_text(lv_screen_active(),"Drum empty - Start supervised test")&&!core.assist.calBusy()&&!core.heat);
  click("Drum empty - Start supervised test");
  auto &a=core.assist;
  assert(a.calState==cubean::CalibrationState::Baseline&&a.calPlan.valid()&&a.calPlan.maxSeconds==4200&&!core.heat);
  if(page>=26){
   a.phase(cubean::CalibrationState::Review,now,"Heat off. Review candidate and explicitly start verification");a.modelTau=1000;a.modelGain=7.38f;a.modelDelay=18;
   a.modelR2=.99997;a.modelRmse=.11f;a.fit.predictOn=.11f;a.fit.predictOff=.12f;
   a.baselineTemp=27.7;a.peak=125;a.offPeak=125;a.propose();a.candidateReady=true;
   core.temp=55;core.lastRx=now;
   if(page==27){
    a.modelGain=3.016f;a.modelTau=210.9f;a.modelDelay=56;a.modelR2=.98025;a.modelRmse=3.75f;
    a.fit.predictOn=12.29f;a.fit.predictOff=.25f;
    a.failures={"Heating R2 0.95082; need >= 0.97","Held-out heating RMSE 12.29 C; maximum 5.87 C"};
    a.failCalibration(core,"Unsupported response; no candidate");
   }
   click("Review / results");
   auto*b=find_text(lv_screen_active(),"Drum empty - Verify now");assert(b&&!core.pid);
   if(page==27){assert(lv_obj_has_state(b,LV_STATE_DISABLED));click("Next check");}
   else if(page==28){
    assert(!lv_obj_has_state(b,LV_STATE_DISABLED));click("Drum empty - Verify now");
    assert(core.pid&&a.temporaryGains);click("Cancel test + cool");assert(!core.pid&&!core.heat&&core.kp==12);
   }
  }
 }else {click("Display options");if(page==8){core.stop();click("Preview idle screen");}}}
 if(page==23||page==24){core.stop();core.owner=cubean::Source::Local;core.fault=false;core.notice="Ready";}
 for(int i=0;i<20;i++){lv_tick_inc(50);lv_timer_handler();}
 if(page==24){click(board_flipped()?"Normal (0°)":"Flipped (180°)");for(int i=0;i<5;i++){lv_tick_inc(50);lv_timer_handler();}}
 std::ofstream f("screen.ppm",std::ios::binary);f<<"P6\n800 480\n255\n";
 for(int i=0;i<800*480;i++){f.put(framebuffer[3*i+2]);f.put(framebuffer[3*i+1]);f.put(framebuffer[3*i]);}
 if(page==23){
  using namespace simulatedFlash;
  const bool boot=board_flipped();
  const char *other=boot?"Normal (0°)":"Flipped (180°)";
  const char *initial=boot?"Flipped (180°)":"Normal (0°)";
  auto advance=[](int ms){while(ms>0){int step=std::min(ms,50);lv_tick_inc(step);lv_timer_handler();ms-=step;}};
  auto locate=[](const char *label){
   auto *b=find_text(lv_layer_top(),label);
   if(!b)b=find_text(lv_screen_active(),label);
   if(!b)std::fprintf(stderr,"No touch target: %s\n",label);
   assert(b);
   lv_area_t a;lv_obj_get_coords(b,&a);
   assert(a.x1>=0&&a.y1>=0&&a.x2<800&&a.y2<480);
   point={(a.x1+a.x2)/2,(a.y1+a.y2)/2};
   if(board_flipped())point={799-point.x,479-point.y};
  };
  auto tap=[&](const char *label){
   advance(100);locate(label);down=true;advance(100);down=false;advance(150);
  };
  auto preview=[](){return find_text(lv_layer_top(),"Keep")!=nullptr;};
  auto corners=[](){
   uint16_t x[]={0,799,799,0,123},y[]={0,0,479,479,78};
   panel.mapPoints(x,y,5);
   if(panel.flipped()){
    assert(x[0]==799&&x[1]==0&&x[2]==0&&x[3]==799&&x[4]==676);
    assert(y[0]==479&&y[1]==479&&y[2]==0&&y[3]==0&&y[4]==401);
   }else{
    assert(x[0]==0&&x[1]==799&&x[2]==799&&x[3]==0&&x[4]==123);
    assert(y[0]==0&&y[1]==0&&y[2]==479&&y[3]==479&&y[4]==78);
   }
  };
  corners();
  tap(initial);assert(!preview()&&board_flipped()==boot);
  core.running=true;tap(other);core.running=false;
  assert(!preview()&&board_flipped()==boot);
  core.cooling=true;tap(other);core.cooling=false;
  assert(!preview()&&board_flipped()==boot);
  core.maintenance=true;tap(other);core.maintenance=false;
  assert(!preview()&&board_flipped()==boot);
  if(!boot){allocationFailure=true;tap(other);allocationFailure=false;assert(!preview()&&!board_flipped());}
  tap(other);assert(preview()&&board_flipped()!=boot&&cubean::loadOrientation()==boot);corners();
  tap("Revert");assert(!preview()&&board_flipped()==boot);
  tap(other);assert(preview());advance(13000);assert(preview());
  // A press held across timeout must not activate a button in the restored UI.
  locate("Keep");down=true;advance(2400);down=false;advance(250);
  assert(!preview()&&board_flipped()==boot&&!commits&&!core.heat&&!core.cooling);
  tap(other);assert(preview());core.fan=28;core.notice="Web fan adjustment";advance(100);
  assert(!preview()&&board_flipped()==boot&&core.fan==28&&core.notice=="Web fan adjustment");core.fan=0;
  failCommit=true;tap(other);tap("Keep");failCommit=false;
  assert(!preview()&&board_flipped()==boot&&!commits&&cubean::loadOrientation()==boot);
  assert(find_text(lv_screen_active(),"Could not save orientation. Restored previous view."));
  tap(other);tap("Keep");advance(15500);
  assert(!preview()&&board_flipped()!=boot&&commits==1&&cubean::loadOrientation()!=boot);
  // Confirm real controls at opposite sides still navigate, and restore 0/180.
  tap("Back to settings");tap("Display options");tap(initial);tap("Keep");corners();
  assert(!preview()&&board_flipped()==boot&&commits==2&&cubean::loadOrientation()==boot);
  assert(find_text(lv_screen_active(),"Screen orientation saved.")&&core.notice=="Web fan adjustment");
  assert(!core.heat&&!core.cooling&&!core.drum&&!core.fan&&!core.running&&!core.pid);
  saved=255;assert(!cubean::loadOrientation());
  printf("PASS theme %d boot %d: alternating RGB888 frames, 5 contacts, preview, Revert, held timeout, busy/OTA guards, save/readback, failure recovery, navigation\n",themeId,boot?180:0);
 }
 // Info never changes outputs and must close on both release and touch loss.
 if(page==10){
  auto*b=find_text(lv_screen_active(),"INFO");assert(lv_obj_get_child_count(lv_layer_top())==1);
  lv_obj_send_event(b,LV_EVENT_RELEASED,nullptr);assert(lv_obj_get_child_count(lv_layer_top())==0);
  lv_obj_send_event(b,LV_EVENT_PRESSED,nullptr);assert(lv_obj_get_child_count(lv_layer_top())==1);
  lv_obj_send_event(b,LV_EVENT_PRESS_LOST,nullptr);assert(lv_obj_get_child_count(lv_layer_top())==0);
  assert(core.heat==55&&core.fan==70&&core.drum==2&&!core.cooling);
 }
 assert(!find_text(lv_screen_active(),"Confirm BT")&&!find_text(lv_screen_active(),"Ack fault"));
 if(page==52||page==53){
  auto tick=[](){lv_tick_inc(300);lv_timer_handler();};
  auto tap=[](const char*label){
   auto*b=find_text(lv_layer_top(),label);assert(b);lv_obj_update_layout(b);
   lv_area_t bounds;lv_obj_get_coords(b,&bounds);
   point={(bounds.x1+bounds.x2)/2,(bounds.y1+bounds.y2)/2};
   if(board_flipped()){point.x=799-point.x;point.y=479-point.y;}
   down=true;for(int i=0;i<4;++i){lv_tick_inc(50);lv_timer_handler();}
   down=false;for(int i=0;i<4;++i){lv_tick_inc(50);lv_timer_handler();}
  };
  if(page==52){
   tap("Mark FC START");tick();
   assert(core.events[cubean::FCs]==600&&!find_text(lv_layer_top(),"Mark FC START"));
   assert(core.heat==55&&core.fan==70&&core.drum==2&&!core.cooling);
  }else{
   tap("STOP +\nCOOL");tick();
   assert(!core.heat&&core.cooling&&core.events[cubean::FCs]<0&&!find_text(lv_layer_top(),"Mark FC START"));
  }
  printf("PASS theme %d orientation %d: bean popup, explicit FC instruction, dismiss, stale alert, missing telemetry, all pages, manual confirmation or STOP\n",themeId,board_flipped()?180:0);
 }
 if(page==47){
  click("FC START\n? 09:54");lv_tick_inc(300);lv_timer_handler();
  assert(core.events[cubean::FCs]==600 && !crack::panel.suggested(core,now));
  assert(find_text(lv_screen_active(),"FC\nSTART"));
  assert(core.heat==55 && core.fan==70 && core.drum==2 && !core.cooling);
 }
 if(page==11){
  int v=soundVolume;click("Volume +");assert(soundVolume==v+10);click("Volume -");assert(soundVolume==v);
  click("Mute / unmute");assert(soundMuted);click("Mute / unmute");assert(!soundMuted);
  click("Test meow");click("Test rawr");click("Test tone");assert(soundTests==3);
 }
 if(page==1&&themeId==3){
  auto findCat=[&](auto&&self,lv_obj_t*o)->lv_obj_t*{if(lv_obj_check_type(o,&lv_image_class)&&lv_obj_get_width(o)==56)return o;for(uint32_t i=0;i<lv_obj_get_child_count(o);i++){auto*r=self(self,lv_obj_get_child(o,i));if(r)return r;}return nullptr;};
  auto*cat=findCat(findCat,lv_screen_active());assert(cat&&!lv_obj_has_flag(cat,LV_OBJ_FLAG_CLICKABLE));
  auto*paw=lv_obj_get_child(lv_obj_get_parent(cat),lv_obj_get_index(cat)+1);auto y=lv_obj_get_y(paw);auto session=core.session;
  assert(!lv_obj_has_flag(paw,LV_OBJ_FLAG_CLICKABLE));for(int i=0;i<5;i++){lv_tick_inc(50);lv_timer_handler();}assert(lv_obj_get_y(paw)!=y&&core.session==session);
 }
 if(page==15){
  auto findInput=[&](auto&&self,lv_obj_t*o)->lv_obj_t*{if(lv_obj_check_type(o,&lv_textarea_class))return o;for(uint32_t i=0;i<lv_obj_get_child_count(o);i++){auto*r=self(self,lv_obj_get_child(o,i));if(r)return r;}return nullptr;};
  auto*input=findInput(findInput,lv_screen_active());assert(input);
  auto heat=core.heat;lv_textarea_set_text(input,"0.025");assert(!core.pid&&core.control.b0==0);
  click("Apply & save");assert(core.control.b0==.025f&&!core.pid&&core.heat==heat);
 }
 if(page==12){
  auto findType=[&](auto&&self,lv_obj_t*o,const lv_obj_class_t*type)->lv_obj_t*{if(lv_obj_check_type(o,type))return o;for(uint32_t i=0;i<lv_obj_get_child_count(o);i++){auto*r=self(self,lv_obj_get_child(o,i),type);if(r)return r;}return nullptr;};
  auto*k=findType(findType,lv_screen_active(),&lv_keyboard_class);assert(k);
  lv_area_t keys;lv_obj_get_coords(k,&keys);assert(keys.x1==16&&keys.x2<400&&keys.y1>=160&&keys.y2<402);
  auto*input=lv_keyboard_get_textarea(k);assert(input&&std::string(lv_textarea_get_text(input))=="200");
  // Exercise the real keypad callback; opening/editing does not start heating.
  lv_textarea_set_text(input,"");
  for(const char*key:{"2","0","5"}){for(uint32_t i=0;i<20;i++){const char*label=lv_buttonmatrix_get_button_text(k,i);if(!label)break;if(std::string(label)==key){lv_buttonmatrix_set_selected_button(k,i);lv_obj_send_event(k,LV_EVENT_VALUE_CHANGED,nullptr);break;}}}
  assert(std::string(lv_textarea_get_text(input))=="205"&&!core.pid&&!core.preheating);
  click("200 C");
  assert(!core.pid);auto*b=find_text(lv_screen_active(),"Start / update preheat");assert(b);
  lv_obj_send_event(b,LV_EVENT_CLICKED,nullptr);assert(core.preheating&&core.pid&&core.setpoint==200&&!core.running);
  auto h=core.heat,f=core.fan;click("CHARGE");assert(!core.preheating&&!core.pid&&core.running&&core.heat==h&&core.fan==f);
 }
 if(page==1){
  // Exercise real touchscreen navigation and action callbacks while Web owns a roast.
  const auto savedSession=core.session;const auto savedCount=core.count;const auto savedStart=core.started;
  core.select(cubean::Source::ArtisanWS,now);assert(core.claimNetwork(cubean::Source::ArtisanWS,7,now));core.heat=55;core.fan=70;core.drum=2;auto oldEpoch=core.controlEpoch;
  auto packet=core.packet(now);
  click("Connect");click("Standalone");assert(core.owner==cubean::Source::Local);
  assert(core.packet(now)==packet&&core.running&&core.session==savedSession&&core.count==savedCount&&core.started==savedStart);
  core.disconnectNetwork(cubean::Source::ArtisanWS,7,oldEpoch);assert(core.heat==55&&!core.cooling);
  click("Roast");for(int i=0;i<2;i++){lv_tick_inc(50);lv_timer_handler();}
  // Independent touch targets must fit the screen and not overlap other buttons.
  std::vector<lv_area_t> areas;
  auto inspect=[&](auto&&self,lv_obj_t*o)->void{
   if(lv_obj_check_type(o,&lv_button_class)){lv_area_t a;lv_obj_get_coords(o,&a);assert(a.x1>=0&&a.y1>=0&&a.x2<800&&a.y2<480);for(auto&b:areas)assert(a.x2<b.x1||a.x1>b.x2||a.y2<b.y1||a.y1>b.y2);areas.push_back(a);}
   for(uint32_t i=0;i<lv_obj_get_child_count(o);i++)self(self,lv_obj_get_child(o,i));
  };inspect(inspect,lv_screen_active());
  std::vector<lv_obj_t*> plus,minus;
  auto collect=[&](auto&&self,lv_obj_t*o)->void{if(lv_obj_check_type(o,&lv_button_class)&&lv_obj_get_child_count(o)){auto*l=lv_obj_get_child(o,0);if(lv_obj_check_type(l,&lv_label_class)){std::string t=lv_label_get_text(l);if(t=="+")plus.push_back(o);if(t=="-")minus.push_back(o);}}for(uint32_t i=0;i<lv_obj_get_child_count(o);i++)self(self,lv_obj_get_child(o,i));};collect(collect,lv_screen_active());
  assert(plus.size()==2&&minus.size()==2);
  core.select(cubean::Source::ArtisanWS,now);assert(core.claimNetwork(cubean::Source::ArtisanWS,7,now));core.heat=55;core.fan=70;core.drum=2;oldEpoch=core.controlEpoch;
  lv_obj_send_event(plus[0],LV_EVENT_CLICKED,nullptr);assert(core.heat==60&&core.fan==70&&core.owner==cubean::Source::Local);
  core.disconnectNetwork(cubean::Source::ArtisanWS,7,oldEpoch);assert(core.heat==60&&!core.cooling);
  assert(core.running&&core.session==savedSession&&core.count==savedCount&&core.started==savedStart);
  lv_obj_send_event(minus[0],LV_EVENT_CLICKED,nullptr);assert(core.heat==55);
  core.select(cubean::Source::ArtisanWS,now);assert(core.claimNetwork(cubean::Source::ArtisanWS,7,now));core.heat=55;core.fan=70;core.drum=2;
  lv_obj_send_event(plus[1],LV_EVENT_CLICKED,nullptr);assert(core.fan==75&&core.heat==55&&core.owner==cubean::Source::Local);
  lv_obj_send_event(minus[1],LV_EVENT_CLICKED,nullptr);assert(core.fan==70);
  click("DRUM\nON");assert(core.drum==0);
  for(int i=0;i<12;i++){lv_tick_inc(50);lv_timer_handler();}click("DRUM\nOFF");assert(core.drum==2);
  auto*drop=find_text(lv_screen_active(),"DROP");assert(drop&&lv_obj_get_width(drop)==106&&lv_obj_get_height(drop)==60);
  click("FC\nEND");assert(core.events[cubean::FCe]>=0);click("SC\nSTART");assert(core.events[cubean::SCs]>=0);
  click("DROP");assert(!core.running&&core.cooling&&core.heat==0);
  for(int i=0;i<12;i++){lv_tick_inc(50);lv_timer_handler();}click("COOL\nON");assert(!core.cooling);
  for(int i=0;i<12;i++){lv_tick_inc(50);lv_timer_handler();}click("COOL\nOFF");assert(core.cooling&&core.heat==0);
  core.heat=20;click("STOP + COOL");assert(core.heat==0&&core.cooling);

 }
 if(page==1){
  // Test the released UI with a real pointer input rather than just sending callbacks.
  auto advance=[&](int ms,float temperature){int step=ms>=1000?500:50;for(int i=0;i<ms;i+=step){now+=step;core.temp=temperature;core.lastRx=now;core.tick(now);lv_tick_inc(step);lv_timer_handler();}};
  auto touch=[&](const char*label){advance(600,core.temp);auto*b=find_text(lv_screen_active(),label);if(!b)fprintf(stderr,"Missing touch label: %s (running=%d cooling=%d)\n",label,core.running,core.cooling);assert(b);lv_area_t a;lv_obj_get_coords(b,&a);point={(a.x1+a.x2)/2,(a.y1+a.y2)/2};if(board_flipped())point={799-point.x,479-point.y};down=true;advance(100,core.temp);down=false;advance(100,core.temp);};
  core.stop();core.owner=cubean::Source::Local;core.fault=false;core.temp=190;core.lastRx=now;advance(600,190);
  touch("CHARGE");assert(core.running);core.heat=55;core.fan=45;core.drum=2;
  for(int second=0;second<720;second++)advance(1000,140+second/12.f);
  assert(core.count>=720&&core.running);
  touch("DROP");assert(!core.running&&core.cooling&&core.heat==0);
  const auto count=core.count;const auto events=core.events;const auto session=core.session;const auto elapsed=core.elapsed(now);
  // Five minutes of cooling crosses the 50 C protocol-state transition.
  for(int second=0;second<300;second++)advance(1000,200-second*.55f);
  touch("COOL\nON");assert(!core.cooling&&core.heat==0&&core.fan==0);
  advance(2000,35);
  assert(core.count==count&&core.events==events&&core.session==session&&core.elapsed(now)==elapsed);
  assert(find_text(lv_screen_active(),"DROP")&&find_text(lv_screen_active(),"COOL\nOFF"));
  for(int i=0;i<50;i++){touch("COOL\nOFF");assert(core.cooling);touch("COOL\nON");assert(!core.cooling);}
  assert(core.count==count&&core.events==events&&core.session==session&&!core.running&&core.heat==0);
  printf("PASS theme %d: pointer touch, 12-minute roast, DROP, 5-minute cool across 50 C, COOL off/on x50; graph samples, elapsed time and milestones retained\n",themeId);
 }
 if(argc>2&&std::atoi(argv[2])==8){
  auto*top=lv_layer_top();if(lv_obj_get_child_count(top)!=1)return 4;
  auto*overlay=lv_obj_get_child(top,0);auto*brand=lv_obj_get_child(overlay,0);auto*art=lv_obj_get_child(overlay,1);
  auto x=lv_obj_get_x(art),y=lv_obj_get_y(art),bx=lv_obj_get_x(brand),by=lv_obj_get_y(brand);auto angle=lv_image_get_rotation(art);
  for(int i=0;i<20;i++){lv_tick_inc(50);lv_timer_handler();}
  if(lv_obj_get_x(art)==x&&lv_obj_get_y(art)==y)return 8;
  if(lv_image_get_rotation(art)==angle)return 9;
  if(lv_obj_get_x(brand)!=bx||lv_obj_get_y(brand)!=by)return 10;
  lv_obj_send_event(lv_obj_get_child(top,0),LV_EVENT_CLICKED,nullptr);
  for(int i=0;i<4;i++){lv_tick_inc(50);lv_timer_handler();}
  if(lv_obj_get_child_count(top)!=0||core.heat!=0)return 5;
  auto*b=find_text(lv_screen_active(),"Preview idle screen");lv_obj_send_event(b,LV_EVENT_CLICKED,nullptr);
  if(lv_obj_get_child_count(top)!=1)return 6;
  core.fault=true;
  for(int i=0;i<4;i++){lv_tick_inc(50);lv_timer_handler();}
  if(lv_obj_get_child_count(top)!=0)return 7;
 }
}

std::string networkStatus="Home Wi-Fi connected",networkAddress="192.168.1.42",networkAPName="Cubean-1234",networkPassword="Capybara1";bool networkAP=false;void network_toggle_ap(){}
