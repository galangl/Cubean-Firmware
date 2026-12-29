#include "app.hpp"
#include "screen.hpp"
#include "crack_monitor.hpp"
#include "crack_gauge.hpp"
#include "crack_web.hpp"
#include "roast_audio.hpp"
#include "fc_examples.hpp"
#include "probe_log.hpp"
#include "roastsense.hpp"
#include "assist_protocol.hpp"
#include "lvgl.h"
#include <cstdarg>
#include <cstring>
#include "capybara_asset.h"
#include "cat_asset.h"
#include "cracked_bean_asset.h"
using namespace cubean;
namespace {
// Avoid invalidating unchanged labels on every telemetry tick.
void labelText(lv_obj_t *label,const char *value){
 if(std::strcmp(lv_label_get_text(label),value)!=0)lv_label_set_text(label,value);
}
void labelTextFmt(lv_obj_t *label,const char *format,...){
 char buffer[2048];va_list args;va_start(args,format);
 std::vsnprintf(buffer,sizeof buffer,format,args);va_end(args);labelText(label,buffer);
}
#define lv_label_set_text labelText
#define lv_label_set_text_fmt labelTextFmt
probe::Config probeConfig;
unsigned wizardPlan=0;

bool drewReady=false,drewEnd=false;
bool cn3Clear=false,replaceLog=false,drewActive=false;
lv_obj_t *probeValues[3]{},*probeStatus=nullptr,*probeQuality=nullptr,*probeSummary=nullptr,*probeFile=nullptr;
bool pendingRender=false,displayDirty=true;
enum OrientationAction { NoAction, Normal, Flipped, Keep, Revert };
OrientationAction orientationAction=NoAction;
lv_obj_t *orientationOverlay=nullptr,*orientationCountdown=nullptr,*orientationHint=nullptr;
const char *orientationResult=nullptr;
uint32_t orientationStart=0;
constexpr uint32_t previewMs=15000;
bool wasFlipped=false;
bool orientationAllowed(){return !core.maintenance && core.updateAllowed(app_now());}
uint32_t lastRefresh=0;
size_t graphCount=SIZE_MAX,graphReferenceCount=SIZE_MAX;
uint32_t graphSession=0,graphMax=0;
const Sample*graphReference=nullptr;
std::string graphReferenceName;
bool graphRor=false;
lv_chart_series_t *agLine=nullptr;
lv_obj_t *meterValue=nullptr,*sensorMsg=nullptr,*sensorAddress=nullptr,*sensorHint=nullptr;
lv_obj_t *meterButtons[5]{},*senseFields[6]{};
uint32_t meterTint(){return themeId==1||themeId==3?0x863eaa:0xdca4ff;}
int markerState[6]={-1,-1,-1,-1,-1,-1};
lv_obj_t *micToggle,*micCheck,*micReset,*micLine,*micNote,*micBadge;
lv_obj_t *fcPercent,*fcTrack,*fcFill,*fcTiming;
lv_obj_t *recordToggle,*recordInfo,*infoLegend,*profileInfo;
lv_obj_t *crackPopup=nullptr;
std::string crackPopupKey;
void hideCrackPopup(){if(crackPopup){lv_obj_delete(crackPopup);crackPopup=nullptr;}crackPopupKey.clear();}
struct Palette{uint32_t bg,panel,text,accent,other;};
const Palette palettes[]={{0x090b0e,0x20242b,0xf4f4f4,0xe63946,0xd77070},{0xf3efe5,0xe6e0d5,0x30332e,0x6023a5,0x527a52},{0x140b12,0x25101d,0xf7f3f5,0x3ce6cf,0xffdf00},{0xfff5e6,0xf4e5d2,0x51301c,0xdc773b,0x258b7c}};
const char* themeNames[]={"Vader","Jedi Linen","Cyberpunk","Cat Cafe"};
const char* pages[]={"Details","Roast","History","Connect","Settings"};
lv_obj_t *beanInput,*noteInput,*weightInput,*keyboard;
lv_obj_t *body,*status,*primary[3],*progress,*heatLabel,*fanLabel,*settingsLabel,*diagnostics,*historyLabel,*chart;
lv_obj_t *doorLabel,*doorInfo;
lv_obj_t *markerButtons[6],*eventCells[7][2],*graphTicks[6],*graphMarks[6],*graphTags[6];lv_chart_series_t *bt,*rr,*ref;int currentPage=1,historyIndex=0,storedIndex=0;
std::string shownFile;
lv_timer_t* refreshTimer;
bool pickQuick=false,pickPredict=false,pickFast=true,editCeiling=false;
lv_obj_t *ceilingBtn=nullptr;
int pickHold=3;
uint32_t reviewEpoch=0,reviewRevision=0;
lv_obj_t *planLabel=nullptr,*minutesLabel=nullptr,*startHeatBtn=nullptr,*finishCoolBtn=nullptr,*cancelHeatBtn=nullptr;
bool newBatchNeeded(){return !core.preheating&&(core.running||core.events[Drop]>=0);}
void openHeatPage(bool confirm){
 reviewEpoch=core.controlEpoch;reviewRevision=core.controlRevision;
 pickQuick=core.preheating&&core.warmup.quick;
 pickPredict=core.preheating&&core.warmup.predictive;
 pickFast=core.preheating?core.warmup.fast:core.warmup.preferFast;
 pickHold=core.preheating?core.warmup.minutes:core.warmup.preferredMinutes;
 currentPage=confirm?21:11;
}
lv_obj_t *catPaw=nullptr,*networkLabel=nullptr,*preheatLabel=nullptr,*targetInput=nullptr,*numberInput=nullptr,*controlDropdown=nullptr,*holdLabel=nullptr,*advancedValues[4]{};
lv_obj_t* assistSummary=nullptr,*verifySummary=nullptr,*verifyButton=nullptr,*saveTest=nullptr,*reviewPrompt=nullptr;
int presetIndex=0;unsigned resultPage=0;uint32_t reviewedRun=0;
uint64_t verifyReadySince=0;
CalibrationPlan screenCal;int calEdit=-1;
const char* calibrationLabel(const CalibrationPlan &p){
 return p.stune?"sTune PI (test) / PID_v1":controllerName(ControllerKind(p.kind));
}
const char*calNames[]={"Baseline seconds","Step seconds","Heat step percent","Fixed fan percent","Temperature ceiling C","Verification target C","Verification band C","Verification dwell seconds","Total time limit seconds"};
float calValue(int i){float v[]={float(screenCal.baselineSeconds),float(screenCal.stepSeconds),screenCal.heat,screenCal.fan,screenCal.tempLimit,screenCal.verifyTarget,screenCal.band,float(screenCal.dwellSeconds),float(screenCal.maxSeconds)};return v[i];}
bool setCalValue(int i,float v){auto p=screenCal;if(v<0||v>CalibrationPlan::maxTotal||v!=floor(v))return false;switch(i){case 0:p.baselineSeconds=v;break;case 1:p.stepSeconds=v;break;case 2:p.heat=v;break;case 3:p.fan=v;break;case 4:p.tempLimit=v;break;case 5:p.verifyTarget=v;break;case 6:p.band=v;break;case 7:p.dwellSeconds=v;break;case 8:p.maxSeconds=v;break;}p.syncReview();if(!p.valid())return false;screenCal=p;return true;}
void assistAction(const char*op){auto*r=cJSON_CreateObject();wire::s(r,"op",op);auto*out=wire::request(core,r,app_now(),true);auto*err=wire::get(out,"error");if(cJSON_IsString(err))core.notice=err->valuestring;cJSON_Delete(out);cJSON_Delete(r);}
int advancedTab=0,editParameter=1;bool updatingDropdown=false;
const int parameterTabs[4][4]={{1,2,3,14},{7,8,9,-1},{10,11,12,13},{4,5,6,14}};
const char*parameterNames[]={"Controller","Kp","Ki","Kd","Heat ceiling (%)","Heat slew (%/s)","Sample interval (ms)","ADRC process gain b0","ADRC control bandwidth","ADRC observer bandwidth","Minimum preheat fan (%)","Ready band (+/- C)","Ready dwell (seconds)","Preheat limit (minutes)","Hold target (C)"};
void controlValues(float*v){float a[]={float(core.control.kind),core.kp,core.ki,core.kd,core.pidMax,core.slew,core.control.periodMs,core.control.b0,core.control.wc,core.control.wo,core.control.preheatFan,core.control.readyBand,core.control.readySeconds,core.control.timeoutMinutes,core.setpoint};std::copy(a,a+15,v);}
std::string changeParameter(int index,float value){float v[15];controlValues(v);v[index]=value;if(index==14)return "PID;SV;"+std::to_string(value);std::string line="CONTROL;CONFIG";for(int i=0;i<14;i++){char buf[32];std::snprintf(buf,sizeof buf,";%.9g",v[i]);line+=buf;}return line;}

lv_obj_t *infoBox=nullptr,*infoText=nullptr,*drumLabel,*coolLabel,*displaySummary,*tempSummary,*controlSummary,*restartSummary;
Palette colors(){return palettes[std::clamp(themeId,0,3)];}
lv_obj_t* text(lv_obj_t*p,const char*s,int x,int y,int w,int font=16){auto*o=lv_label_create(p);lv_label_set_text(o,s);lv_obj_set_pos(o,x,y);lv_obj_set_width(o,w);lv_obj_set_style_text_color(o,lv_color_hex(colors().text),0);lv_obj_set_style_text_font(o,font==28?&lv_font_montserrat_28:font==14?&lv_font_montserrat_14:&lv_font_montserrat_16,0);return o;}
void hideInfo(){if(infoBox){lv_obj_delete(infoBox);infoBox=nullptr;infoText=nullptr;}}
void infoEvent(lv_event_t*e){
 auto code=lv_event_get_code(e);
 if(code==LV_EVENT_RELEASED||code==LV_EVENT_PRESS_LOST){hideInfo();return;}
 if(code!=LV_EVENT_PRESSED||infoBox)return;
 infoBox=lv_obj_create(lv_layer_top());lv_obj_set_pos(infoBox,16,108);lv_obj_set_size(infoBox,320,188);
 lv_obj_set_style_bg_color(infoBox,lv_color_hex(colors().panel),0);lv_obj_set_style_bg_opa(infoBox,LV_OPA_COVER,0);
 lv_obj_set_style_border_color(infoBox,lv_color_hex(colors().accent),0);lv_obj_set_style_pad_all(infoBox,12,0);
 lv_obj_remove_flag(infoBox,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(infoBox,LV_OBJ_FLAG_SCROLLABLE);
 infoText=text(infoBox,"",0,0,290); // Populated immediately, then refreshed while held.
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 lv_label_set_text_fmt(infoText,"LIVE STATUS\n\nControl: %s\nBean temperature: %s\nSD card: %s\n\nRelease INFO to close",sourceName(core.owner),core.fresh(app_now())?"Live":"Missing",sdFailed?"Error":sdReady?"Ready":"Not detected");
 xSemaphoreGive(coreMutex);
}
void action(lv_event_t*e);void render();
lv_obj_t *idleOverlay=nullptr,*idleArt=nullptr,*idleHint=nullptr,*idleDots[3]{};
uint32_t idleStarted=0;
void closeIdle(){if(idleOverlay){lv_obj_delete_async(idleOverlay);idleOverlay=nullptr;}}
void idleTick(lv_timer_t*){
 if(catPaw)lv_obj_set_y(catPaw,350+int(5*(.5f+.5f*std::sin(lv_tick_get()/220.f))));
 if(!idleOverlay)return;
 xSemaphoreTake(coreMutex,portMAX_DELAY);bool allowed=core.canIdle();xSemaphoreGive(coreMutex);
 if(!allowed){closeIdle();return;}
 float t=(lv_tick_get()-idleStarted)/1000.f;
 // Animate only the transparent character; the heading and footer stay fixed.
 lv_obj_set_pos(idleArt,190+int(8*std::sin(t*1.7f)),50+int(5*std::sin(t*3.4f)));
 lv_image_set_rotation(idleArt,int(35*std::sin(t*1.7f))); // tenths of a degree
 lv_obj_set_style_opa(idleHint,160+int(95*(.5f+.5f*std::sin(t*2))),0);
 for(int i=0;i<3;i++)lv_obj_set_y(idleDots[i],388-int(5*std::max(0.f,std::sin(t*3-i*.8f))));
}
void showIdle(){
 if(idleOverlay)return;
 idleStarted=lv_tick_get();idleOverlay=lv_obj_create(lv_layer_top());lv_obj_remove_style_all(idleOverlay);lv_obj_set_size(idleOverlay,800,480);lv_obj_set_style_bg_color(idleOverlay,lv_color_hex(0x140712),0);lv_obj_set_style_bg_opa(idleOverlay,255,0);lv_obj_remove_flag(idleOverlay,LV_OBJ_FLAG_SCROLLABLE);lv_obj_add_flag(idleOverlay,LV_OBJ_FLAG_CLICKABLE);
 lv_obj_add_event_cb(idleOverlay,[](lv_event_t*){closeIdle();},LV_EVENT_CLICKED,nullptr);
 auto*brand=text(idleOverlay,"C U B E A N",0,14,800,28);lv_obj_set_style_text_color(brand,lv_color_hex(0xfff0d5),0);lv_obj_set_style_text_align(brand,LV_TEXT_ALIGN_CENTER,0);
 idleArt=lv_image_create(idleOverlay);lv_image_set_src(idleArt,capyImage());lv_obj_remove_flag(idleArt,LV_OBJ_FLAG_CLICKABLE);
 lv_image_set_pivot(idleArt,210,140);lv_obj_set_pos(idleArt,190,50);
 auto*footer=lv_obj_create(idleOverlay);lv_obj_remove_style_all(footer);lv_obj_set_pos(footer,0,335);lv_obj_set_size(footer,800,145);lv_obj_set_style_bg_color(footer,lv_color_hex(0x140712),0);lv_obj_set_style_bg_opa(footer,255,0);lv_obj_remove_flag(footer,LV_OBJ_FLAG_CLICKABLE);
 auto*title=text(idleOverlay,"Taking a bean break",0,340,800,28);lv_obj_set_style_text_color(title,lv_color_hex(0xfff0d5),0);lv_obj_set_style_text_align(title,LV_TEXT_ALIGN_CENTER,0);
 for(int i=0;i<3;i++){idleDots[i]=lv_obj_create(idleOverlay);lv_obj_remove_style_all(idleDots[i]);lv_obj_set_pos(idleDots[i],370+25*i,388);lv_obj_set_size(idleDots[i],10,10);lv_obj_set_style_radius(idleDots[i],5,0);lv_obj_set_style_bg_color(idleDots[i],lv_color_hex(0x3ce6cf),0);lv_obj_set_style_bg_opa(idleDots[i],255,0);lv_obj_remove_flag(idleDots[i],LV_OBJ_FLAG_CLICKABLE);}
 idleHint=text(idleOverlay,"Tap anywhere to wake",0,430,800);lv_obj_set_style_text_color(idleHint,lv_color_hex(0xfff0d5),0);lv_obj_set_style_text_align(idleHint,LV_TEXT_ALIGN_CENTER,0);
}
void panel(int x,int y,int w,int h){auto*o=lv_obj_create(body);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);lv_obj_set_style_bg_color(o,lv_color_hex(colors().panel),0);lv_obj_set_style_border_color(o,lv_color_hex(colors().accent),0);lv_obj_set_style_border_width(o,1,0);lv_obj_set_style_radius(o,themeId==2?2:7,0);lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE);}

lv_obj_t* button(lv_obj_t*p,const char*s,int x,int y,int w,int id,bool danger=false,int h=48){auto*o=lv_button_create(p);lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);lv_obj_set_style_pad_all(o,3,0);lv_obj_set_style_radius(o,themeId==2?2:7,0);lv_obj_set_style_bg_color(o,lv_color_hex(danger?0xa81d35:colors().panel),0);lv_obj_set_style_border_color(o,lv_color_hex(danger?0xff4055:colors().accent),0);lv_obj_set_style_border_width(o,1,0);if(themeId==2&&(id==0||id==1))lv_obj_set_style_bg_color(o,lv_color_hex(colors().other),0);auto*l=lv_label_create(o);lv_label_set_text(l,s);lv_obj_set_style_text_color(l,lv_color_hex(danger?0xffffff:themeId==2&&(id==0||id==1)?0x140b12:colors().text),0);lv_obj_set_style_text_font(l,(id>=0&&id<4)?&lv_font_montserrat_28:&lv_font_montserrat_16,0);lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);lv_obj_center(l);lv_obj_add_event_cb(o,action,LV_EVENT_CLICKED,(void*)intptr_t(id));return o;}
void action(lv_event_t*e){int id=intptr_t(lv_event_get_user_data(e));std::string cmd;bool rebuild=false,save=false;int hist=-2;
 if(id==2700){if(pendingRender||currentPage>=2)return;currentPage=24;pendingRender=true;return;}
 if(id>=2701&&id<=2703){
  if(pendingRender||currentPage!=24)return;
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  auto &g=core.beanDoor;
  const auto t=app_now();
  if(!core.running&&!core.maintenance&&!core.assist.busy()&&!core.releaseAt&&!g.waiting&&g.online(t)){
   if(id==2703&&g.position==door::Lock&&!g.missed){
    g.confirmed=true;currentPage=1;pendingRender=true;
   }else if(id!=2703&&!core.heat&&!core.pid&&!core.preheating&&!core.cooling&&!core.drum){
    chute::driveDoor(g,id==2701?door::Lock:door::Release,t);
   }
  }
  xSemaphoreGive(coreMutex);return;
 }
 if(id==200 && chute::online() && chute::latest.left){chute::closeNow();return;}
 uint32_t commandEpoch=0,commandRevision=0;
 if(id>=601&&id<=605){
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  const bool available=core.meterPairingAllowed(app_now());
  const bool checking=available&&!core.running;
  xSemaphoreGive(coreMutex);
  auto v=rsp::view(app_now());
  if(id==605)rsp::action(rsp::Action::Disconnect);
  else if(id==604&&v.testing)rsp::action(rsp::Action::End);
  else if(available){
   if(id==601)rsp::action(rsp::Action::Find);
   if(id==602)rsp::action(rsp::Action::Next);
   if(id==603)rsp::action(rsp::Action::Link);
   if(id==604&&checking)rsp::action(rsp::Action::Test);
  }
  displayDirty=true;return;
 }
 if(id>=550&&id<=553){
  if(orientationAction==NoAction){
   if(!orientationOverlay&&currentPage==6&&(id==550||id==551))orientationAction=id==551?Flipped:Normal;
   if(orientationOverlay&&(id==552||id==553))orientationAction=id==552?Keep:Revert;
  }
  return;
 }
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 if(id==780||id==781||id==782){
  if(crackPopup && !crackPopupKey.empty()){
   cmd=std::string(id==780?"FC_ACCEPT;":id==782?"FC_FALSE!;":"FC_REJECT;")+crackPopupKey;
   commandEpoch=core.controlEpoch;commandRevision=core.controlRevision;
  }
 }else if(id==700){
  currentPage=22;cn3Clear=false;replaceLog=false;rebuild=true;
 }else if(id>=701&&id<=710&&currentPage==22){
  if(id==706)probe::stop();
  else if(probe::state.active&&!probe::state.stopping){
   auto &w=probe::state.wizard;
   if(id==708&&w.ready())w.next();
   if(id==709&&!w.ready())w.next();
   if(id==710)w.retry();
  }else if(!probe::state.active){
   if(id==707)wizardPlan=(wizardPlan+1)%3;
   if(id!=705)replaceLog=false;
   if(id==701)probeConfig.wires=probeConfig.wires==4?2:probeConfig.wires+1;
   if(id==702)probeConfig.rref=probeConfig.rref==430?400:430;
   if(id==703)probeConfig.hz=probeConfig.hz==60?50:60;
   if(id==704)cn3Clear=!cn3Clear;
   if(id==705){
    if(probe::start(probeConfig,cn3Clear,replaceLog)){probe::state.wizard.plan=wizardPlan;cn3Clear=false;replaceLog=false;}
    else replaceLog=cn3Clear&&probe::state.total&&!replaceLog;
   }
  }
  rebuild=true;
 }else if(id>=100&&id<105){editCeiling=false;currentPage=id-100;rebuild=true;}
 else if(id>=200&&id<206)cmd=std::string("MARK;")+eventNames[id-200];
 else if(id<4){int v=id<2?core.heat:core.fan;cmd=std::string(id<2?"OT1;":"OT2;")+std::to_string(std::clamp(v+(id%2?controlStep:-controlStep),0,100));}
 else if(id==4)cmd=std::string("DRUM;")+(core.drum?"0":"100");
 else if(id==5)cmd=core.cooling?"COOL;0":"COOL;100";
 else if(id==6)cmd="ESTOP";
 else if(id==8)cmd=core.pid?"PID;OFF":"PID;ON";
 else if(id==9||id==10)cmd="PID;SV;"+std::to_string(std::clamp(core.setpoint+(id==9?-5:5),5.f,220.f));
 else if(id==400||id==403){openHeatPage(id==403||newBatchNeeded());rebuild=true;}
 else if(id==401)cmd="PREHEAT;"+std::string(lv_textarea_get_text(targetInput))+(pickFast?";80;":";0;")+std::to_string(pickHold)+(pickQuick?";QUICK":pickPredict?";PREDICT":"");
 else if(id==402)cmd="PREHEAT;CANCEL";
 else if(id==404)cmd="NEWROAST";
 else if(id==405){
  if(pickQuick){pickQuick=false;pickFast=false;}
  else if(pickFast&&core.control.kind==1)pickQuick=true;
  else if(pickPredict){pickPredict=false;pickFast=false;}
  else if(pickFast&&core.control.kind==0)pickPredict=true;
  else pickFast=!pickFast;
 }
 else if(id==406)cmd="COOL;0";
 else if(id==407||id==408)pickHold=std::clamp(pickHold+(id==407?-1:1),0,PreheatPlan::MaxMinutes);
 else if(id==409){editCeiling=true;editParameter=4;calEdit=-1;currentPage=12;rebuild=true;}
 else if(id>=410&&id<413){const char*presets[]={"180","200","210"};lv_textarea_set_text(targetInput,presets[id-410]);}
 else if(id>=420&&id<424){advancedTab=id-420;rebuild=true;}
 else if(id>=430&&id<434){int parameter=parameterTabs[advancedTab][id-430];if(parameter>=0){editParameter=parameter;calEdit=-1;currentPage=12;rebuild=true;}}
 else if(id==610){currentPage=20;rebuild=true;app_files("");}
 else if(id==611)storedIndex=std::max(0,storedIndex-1);
 else if(id==612)storedIndex=std::min(std::max(0,int(storedFiles.size())-1),storedIndex+1);
 else if(id==613&&!shownFile.empty())app_files(shownFile.c_str());
 else if(id==614)app_files("");
 else if(id==600){currentPage=19;rebuild=true;}
 else if(id==500||id==501||id==502){currentPage=id==500?14:id==501?15:16;rebuild=true;}
 else if(id>=510&&id<=515){const char*ops[]={"profileStart","profilePause","profileResume","calibrationCancel","calibrationSave","presetRollback"};assistAction(ops[id-510]);}
 else if(id==516){presetIndex=std::max(0,presetIndex-1);rebuild=true;}
 else if(id==517){presetIndex=std::min(int(core.assist.saved.presetCount)-1,presetIndex+1);rebuild=true;}
 else if(id==518){if(presetIndex>=0&&presetIndex<int(core.assist.saved.presetCount)){auto e=core.assist.applyPreset(core,core.assist.saved.presets[presetIndex]);core.notice=e.empty()?core.assist.message:e;++core.controlRevision;}}
 else if(id==519){auto p=PidPreset::capture(core);p.revision=core.controlRevision;std::snprintf(p.name,sizeof p.name,"Screen preset %lu",(unsigned long)p.revision);auto e=core.assist.savePreset(core,p);core.notice=e.empty()?core.assist.message:e;++core.controlRevision;}
 else if(id==520&&currentPage==15){
  if(screenCal.stune&&screenCal.heat>core.pidMax)core.notice="Lower the step or configure Heat ceiling first in Advanced PID / ADRC.";
  else {currentPage=17;rebuild=true;}
 }
 else if(id==521&&currentPage==17){auto e=core.assist.calibrate(core,screenCal,app_now());core.notice=e.empty()?core.assist.message:e;++core.controlRevision;if(e.empty())currentPage=14;rebuild=true;}
 else if(id==523){
  // Navigation only. Never turn an earlier tap on a different page into heat.
  editCeiling=false;calEdit=-1;reviewedRun=core.assist.runId;verifyReadySince=0;
  resultPage=0;currentPage=18;rebuild=true;
 }
 else if(id==524&&currentPage==18&&!pendingRender&&reviewedRun&&verifyButton&&
         !lv_obj_has_state(verifyButton,LV_STATE_DISABLED)){
  auto e=core.assist.verify(core,app_now(),reviewedRun);
  if(e.empty()){++core.controlRevision;currentPage=14;rebuild=true;core.notice=core.assist.message;}
  else core.notice=e;
 }
 else if(id==525){auto n=core.assist.failures.size();if(n)resultPage=(resultPage+1)%n;}
 else if(id>=526&&id<=529&&currentPage==15){
  // sTune chooses gains for Standard PID_v1. It is only a calibration choice.
  screenCal.selectMethod(id==529,id-526);
  if(screenCal.heat>screenCal.maxHeat())screenCal.heat=CalibrationPlan{}.heat;
  rebuild=true;
 }
 else if(id>=530&&id<539){calEdit=id-530;currentPage=12;rebuild=true;}
 else if(id==440&&calEdit>=0){const char*v=lv_textarea_get_text(numberInput);char*end;float f=strtof(v,&end);if(*end||!std::isfinite(f)||!setCalValue(calEdit,f))core.notice=calEdit==2?"Enter a whole heat percentage in the range shown.":"Check limits: total must cover the heat step plus 3510 s (max 4800 s)";else{calEdit=-1;currentPage=15;rebuild=true;}}
 else if(id==440){const char*value=lv_textarea_get_text(numberInput);char*end;float v=std::strtof(value,&end);if(end==value||*end||!std::isfinite(v))core.notice="Enter a valid number";else cmd=changeParameter(editParameter,v);}
 else if(id==441){currentPage=editCeiling?11:calEdit>=0?15:9;editCeiling=false;calEdit=-1;rebuild=true;}
 else if(id==11){themeId=(themeId+1)%4;rebuild=save=true;}
 else if(id==14)save=true;
 else if(id==15)cmd="OFF";
 else if(id>=20&&id<26){int n=(id-20)/2;float v=n==0?core.kp:n==1?core.ki:core.kd;float step=n==1?.1f:1.f;cmd=std::string("PID;")+(n==0?"KP;":n==1?"KI;":"KD;")+std::to_string(std::clamp(v+(id%2?step:-step),0.f,100.f));}
 else if(id==26||id==27)cmd="PID;MAX;"+std::to_string(std::clamp(core.pidMax+(id==26?-5:5),5.f,100.f));
 else if(id==28||id==29)cmd="PID;SLEW;"+std::to_string(std::clamp(core.slew+(id==28?-1:1),1.f,100.f));
 else if(id==30)historyIndex=std::max(0,historyIndex-1);
 else if(id==31)historyIndex=std::min(std::max(0,int(historyFiles.size())-1),historyIndex+1);
 else if(id==32)hist=historyIndex;
 else if(id==33){referenceSamples.clear();referenceName.clear();}
 else if(id==34)hist=-1;
 else if(id==40){if(core.running)core.notice="Finish current roast before editing next batch";else {currentPage=5;rebuild=true;}}
 else if(id==42){char*end;float w=strtof(lv_textarea_get_text(weightInput),&end);if(*end||!std::isfinite(w)||w<0||w>10000)core.notice="Weight must be 0-10000 grams";else {core.beans=lv_textarea_get_text(beanInput);core.notes=lv_textarea_get_text(noteInput);core.weight=w;currentPage=0;rebuild=true;core.notice="Batch details saved; tap Charge to record";}}
 else if(id==51){if(core.canIdle())showIdle();else core.notice="Idle preview requires Standalone, outputs off, no roast or fault";}
 else if(id==70){soundMuted=!soundMuted;save=true;}
 else if(id==71||id==72){soundVolume=std::clamp(soundVolume+(id==71?-10:10),0,100);save=true;}
 else if(id==73){currentPage=10;rebuild=true;}
 else if(currentPage==10 && id==77)crack::panel.toggle();
 else if(currentPage==10 && id==78 && crack::canCheck(core))crack::panel.check(core,app_now());
 else if(currentPage==10 && id==79){if(crack::panel.reading.alert)crack::panel.excluded=true;crack::panel.clear();}
 else if(currentPage==10 && id==80){currentPage=23;rebuild=true;}
 else if(currentPage==23 && id==81){
  auto& rec=roast_audio::capture;
  rec.toggle(core,app_now(),sdReady&&!sdFailed&&audioReady);
  if(rec.phase==roast_audio::Phase::Armed && !crack::panel.enabled)crack::panel.toggle();
 }
 else if(id==52){currentPage=9;rebuild=true;}
 else if(id==53){currentPage=4;rebuild=true;}
 else if(id==54){currentPage=13;rebuild=true;}
 else if(id==50){currentPage=7;rebuild=true;}
 else if(id==44){currentPage=6;orientationResult=nullptr;rebuild=true;}
 else if(id==45){displayF=!displayF;save=true;}
 else if(id==46||id==47){brightness=std::clamp(brightness+(id==46?-10:10),10,100);save=true;}
 else if(id==48){controlStep=controlStep==1?5:controlStep==5?10:1;save=true;}
 else if(id==49){showRor=!showRor;save=true;}
 else if(id==43)cmd="FILTER;"+std::to_string(core.filter%5+1);
 else if(id>=60&&id<=62){controlStep=id==60?1:id==61?5:10;save=true;}
 xSemaphoreGive(coreMutex);
 if(id>=300&&id<305)app_select(Source(id-300));
 if(id==305)network_toggle_ap();
 if(!cmd.empty()){
  bool reviewed=id==404||id==401||id==406;
  auto result=app_command(cmd,Source::Local,reviewed?reviewEpoch:commandEpoch,reviewed?reviewRevision:commandRevision);
  if(result.empty()&&(id==401||id==440)){currentPage=id==401?1:9;rebuild=true;}
  if(result.empty()&&id==440&&editCeiling){
   editCeiling=false;currentPage=11;
   xSemaphoreTake(coreMutex,portMAX_DELAY);reviewEpoch=core.controlEpoch;reviewRevision=core.controlRevision;xSemaphoreGive(coreMutex);
  }
  if(result.empty()&&(id==404||id==406||id==402)){
   xSemaphoreTake(coreMutex,portMAX_DELAY);openHeatPage(false);xSemaphoreGive(coreMutex);rebuild=true;
  }
  if(reviewed&&!result.empty()&&result.find("Controls changed")!=std::string::npos){currentPage=1;rebuild=true;}
 }
 if(id==46||id==47)app_brightness();
 if(id>=74&&id<=76)app_sound(id-74,true);
 if(save)app_save_settings();
 if(hist!=-2)app_history(hist);
 if(rebuild)pendingRender=true;
 displayDirty=true;
}
void highlightOrientation(lv_obj_t *choice){
 lv_obj_set_style_bg_color(choice,lv_color_hex(colors().accent),0);
 lv_obj_set_style_text_color(lv_obj_get_child(choice,0),lv_color_hex(themeId==1?0xffffff:0x100c09),0);
}
void showOrientationPreview(){
 orientationStart=lv_tick_get();
 auto *overlay=orientationOverlay=lv_obj_create(lv_layer_top());
 lv_obj_remove_style_all(overlay);
 lv_obj_set_size(overlay,800,480);
 lv_obj_set_style_bg_opa(overlay,LV_OPA_COVER,0);
 lv_obj_set_style_bg_color(overlay,lv_color_hex(colors().bg),0);
 lv_obj_add_flag(overlay,LV_OBJ_FLAG_CLICKABLE);
 lv_obj_remove_flag(overlay,LV_OBJ_FLAG_SCROLLABLE);
 auto center=[&](const char *s,int y,int font){
  auto *label=text(overlay,s,24,y,752,font);
  lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);
  return label;
 };
 center(board_flipped()?"FLIPPED  /  180°":"NORMAL  /  0°",80,16);
 center("Keep this screen orientation?",124,28);
 orientationCountdown=center("",186,16);
 button(overlay,"Revert",110,264,278,553,false,76);
 highlightOrientation(button(overlay,"Keep",412,264,278,552,false,76));
}
// Handle rotation after input dispatch. The previous orientation remains the
// boot default until an explicit Keep; no settings writes on timeout or Revert.
void serviceOrientation(){
 if(!orientationOverlay&&orientationAction==NoAction)return;
 auto request=orientationAction;
 orientationAction=NoAction;
 xSemaphoreTake(coreMutex,portMAX_DELAY);
 bool allowed=orientationAllowed();
 xSemaphoreGive(coreMutex);
 if(!orientationOverlay){
  if(currentPage!=6||pendingRender||idleOverlay||(request!=Normal&&request!=Flipped))return;
  wasFlipped=board_flipped();
  if(wasFlipped==(request==Flipped))return;
  orientationResult=nullptr;
  displayDirty=true;
  if(!allowed)return;
  if(!board_flip(!wasFlipped)){orientationResult="Not enough display memory to rotate. Orientation unchanged.";return;}
  showOrientationPreview();
 }
 const uint32_t elapsed=lv_tick_get()-orientationStart;
 if(allowed&&elapsed<previewMs&&request!=Revert&&request!=Keep){
  const unsigned seconds=(previewMs-elapsed+999)/1000;
  lv_label_set_text_fmt(orientationCountdown,"Reverting in %u second%s unless you tap Keep.",seconds,seconds==1?"":"s");
  return;
 }
 const bool confirm=allowed&&elapsed<previewMs&&request==Keep;
 if(confirm&&board_save_orientation())orientationResult="Screen orientation saved.";
 else {
  board_flip(wasFlipped);
  if(allowed)orientationResult=confirm?"Could not save orientation. Restored previous view.":"Previous screen orientation restored.";
 }
 lv_obj_delete(orientationOverlay);
 orientationOverlay=orientationCountdown=nullptr;
 pendingRender=true;
}
void showGauge(uint64_t now){
 const auto g=crack::gauge(crack::panel,core,now,audioReady);
 const bool dark=themeId==0||themeId==2;
 const uint32_t color=g.percent>=100?(dark?0xff7c75:0xb32234):g.percent>=70?(dark?0xff994c:0xbe5209):
   g.percent>=45?(dark?0xffd14c:0xa56b00):(dark?0x51dcbf:0x137360);
 if(g.percent<0)lv_label_set_text(fcPercent,"FC  --");
 else lv_label_set_text_fmt(fcPercent,"FC  %d%%",g.percent);
 if(g.pops>0 && g.percent<90)lv_label_set_text(fcTiming,"Listen for pops");
 else if(g.eta>0)lv_label_set_text_fmt(fcTiming,"FC in ~%d:%02d",g.eta/60,g.eta%60);
 else lv_label_set_text(fcTiming,g.timing);
 if(g.percent<=0)lv_obj_add_flag(fcFill,LV_OBJ_FLAG_HIDDEN);
 else {
  lv_obj_remove_flag(fcFill,LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_width(fcFill,(230*g.percent+50)/100);
  lv_obj_set_style_bg_color(fcFill,lv_color_hex(color),0);
 }
}
// Persistent, non-modal card: the main outputs and milestone row stay accessible.
// Called under coreMutex; the same alert key is checked again when a button is tapped.
void showCrackPopup(uint64_t now){
 if(!crack::panel.suggested(core,now)){hideCrackPopup();return;}
 const auto key=crack::alertKey(crack::panel,app_boot_id());
 if(crackPopup && key==crackPopupKey)return;
 hideCrackPopup();hideInfo();closeIdle();crackPopupKey=key;
 crackPopup=lv_obj_create(lv_layer_top());
 lv_obj_set_pos(crackPopup,16,117);lv_obj_set_size(crackPopup,536,250);
 lv_obj_remove_flag(crackPopup,LV_OBJ_FLAG_SCROLLABLE);
 lv_obj_set_style_pad_all(crackPopup,0,0);
 lv_obj_set_style_bg_color(crackPopup,lv_color_hex(0xfff0c5),0);
 lv_obj_set_style_bg_opa(crackPopup,LV_OPA_COVER,0);
 lv_obj_set_style_border_color(crackPopup,lv_color_hex(0xd18c12),0);
 lv_obj_set_style_border_width(crackPopup,2,0);
 lv_obj_set_style_radius(crackPopup,themeId==2?2:12,0);
 auto* bean=lv_image_create(crackPopup);lv_image_set_src(bean,crackedBeanImage());
 lv_obj_set_pos(bean,12,12);lv_obj_remove_flag(bean,LV_OBJ_FLAG_CLICKABLE);
 auto* title=text(crackPopup,crack::panel.reading.agreement?"FC? Both agree":"First crack?",148,16,370,28);
 const auto evidence=crack::context(crack::panel,core,now,audioReady,crack::history.estimate(core));
 auto* detail=text(crackPopup,crack::summary(evidence.support),148,58,370,16);
 auto* hint=text(crackPopup,"Tap FC START to mark it\nand start development timing.",148,88,370);
 auto* times=text(crackPopup,"",16,151,500,14);
 for(auto* label:{title,detail,hint,times})lv_obj_set_style_text_color(label,lv_color_hex(0x352003),0);
 auto first=crack::panel.reading.first/1000,alert=crack::panel.reading.alert/1000;
 lv_label_set_text_fmt(times,"%d pops  |  First %02u:%02u  |  Alert %02u:%02u",crack::panel.reading.heard(),first/60,first%60,alert/60,alert%60);
 auto* mark=button(crackPopup,"FC START",12,184,124,780);
 auto* dismiss=button(crackPopup,"Dismiss",284,184,100,781);
 button(crackPopup,"False Alarm",141,184,138,782);
 button(crackPopup,"STOP +\nCOOL",388,184,128,6,true);
 lv_obj_set_style_bg_color(mark,lv_color_hex(0x422903),0);
 lv_obj_set_style_border_color(mark,lv_color_hex(0x422903),0);
 lv_obj_set_style_text_color(lv_obj_get_child(mark,0),lv_color_hex(0xfff7df),0);
 lv_obj_set_style_bg_color(dismiss,lv_color_hex(0xfff0c5),0);
 lv_obj_set_style_border_color(dismiss,lv_color_hex(0x986913),0);
 lv_obj_set_style_text_color(lv_obj_get_child(dismiss,0),lv_color_hex(0x352003),0);
}
void showCrack(uint64_t now) {
 const auto& m=crack::panel;
 const auto& r=m.reading;
 const bool current=m.session==core.session;
 const bool candidate=m.suggested(core,now);
 const bool testing=m.checking(core,now);
 const bool listening=(m.enabled && crack::window(core,now,roast_audio::capture.active())) || testing;
 const bool live=current && r.updated && now>=r.updated && now-r.updated<1000;
 const unsigned first=r.first/1000,alert=r.alert/1000;
 if(currentPage<2){
  const char* badge=!m.enabled || core.events[FCs]>=0?"":m.error||!audioReady?"Mic error":
    candidate?"FC?":!listening?"Baseline":!live?"Starting":r.silent?"Mic quiet":
    !r.ready?"Settling":r.clipped?"Clipping":r.pops>=2?"2 pops":r.pops==1?"1 pop":"Listening";
  lv_label_set_text(micBadge,badge);
  auto* b=markerButtons[FCs];
  auto* l=lv_obj_get_child(b,0);
  if(candidate)lv_label_set_text_fmt(l,"FC START\n? %02u:%02u",first/60,first%60);
  else lv_label_set_text(l,"FC\nSTART");
  const int state=candidate?2:core.events[FCs]>=0;
  if(markerState[FCs]!=state){
   markerState[FCs]=state;
   lv_obj_set_style_border_width(b,state?3:1,0);
   lv_obj_set_style_border_color(b,lv_color_hex(state?colors().other:colors().accent),0);
   lv_obj_set_style_bg_color(b,lv_color_hex(candidate?0xffc857:colors().panel),0);
   lv_obj_set_style_text_color(l,lv_color_hex(candidate?0x241700:colors().text),0);
  }
  return;
 }
 lv_label_set_text(lv_obj_get_child(micToggle,0),m.enabled?"Crack assist: ON":"Crack assist: OFF");
 lv_label_set_text(lv_obj_get_child(micCheck,0),testing?"End mic check":"Check mic (10 s)");
 if(crack::canCheck(core))lv_obj_remove_state(micCheck,LV_STATE_DISABLED);
 else lv_obj_add_state(micCheck,LV_STATE_DISABLED);
 if(candidate || m.error)lv_obj_remove_state(micReset,LV_STATE_DISABLED);
 else lv_obj_add_state(micReset,LV_STATE_DISABLED);
 if(m.error || !audioReady)lv_label_set_text(micLine,"Mic unavailable. Use FC START manually.");
 else if(current && r.alert)
  lv_label_set_text_fmt(micLine,"Possible first pop %02u:%02u    |    Cluster %02u:%02u",first/60,first%60,alert/60,alert%60);
 else if(listening && live)
  lv_label_set_text_fmt(micLine,"%s    |    Peak %d dBFS    |    %s",
   testing?"Mic check":"Listening",r.level,r.silent?"No signal":r.clipped?"Clipping":r.ready?"Signal OK":"Settling");
 else lv_label_set_text(micLine,listening?"Preparing microphone...":!m.enabled?"Off. Check the mic with all outputs off.":
  core.events[FCs]>=0?"FC marked. Listening stopped.":"Noise from 0:15. Alerts from 2:00 and 170°C BT.");
 if(!testing)lv_label_set_text_fmt(micNote,"FC10 %s | %u batches | %s | %s",r.rawOnly?"raw":"hybrid",unsigned(crack::book.count),
  crack::levelName(core.running?m.level:crack::book.choose()),!sdReady?"RAM only":crack::saveError?"SD error":crack::dirty?"Save pending":"SD");
 else lv_label_set_text(micNote,testing?"Speak near the screen. Watch the peak change. No audio is saved.":
  "Amber FC START shows the first pop in a group. Tap to mark the current time.");
}
void showRecording(){
 using roast_audio::Phase;
 const auto& rec=roast_audio::capture;
 const bool armed=rec.phase==Phase::Armed,busy=rec.phase==Phase::Closing;
 const bool error=rec.phase==Phase::Error;
 const char* badge=armed?"ARM | INFO":rec.active()?"REC | INFO":busy?"SAVE | INFO":error?"ERR | INFO":"INFO";
 if(strcmp(lv_label_get_text(infoLegend),badge)){
  lv_label_set_text(infoLegend,badge);
  const auto ink=(rec.active()||error)?((themeId==1||themeId==3)?0xa62220:0xff9898):colors().text;
  lv_obj_set_style_text_color(infoLegend,lv_color_hex(ink),0);
 }
 if(currentPage!=23)return;
 const bool can=rec.canArm(core,sdReady&&!sdFailed&&audioReady);
 if(armed || rec.active() || can)lv_obj_remove_state(recordToggle,LV_STATE_DISABLED);
 else lv_obj_add_state(recordToggle,LV_STATE_DISABLED);
 lv_label_set_text(lv_obj_get_child(recordToggle,0),armed?"Cancel recording":rec.active()?"Stop recording":busy?"Saving...":"Record next roast");
 const char* reason=error?rec.marks.error:busy?"Saving audio - leave card in place":
   rec.active()?"Recording to SD":armed?"Armed for the next CHARGE":
   !sdReady||sdFailed?"Check SD card before arming":!audioReady?"Audio unavailable":
   rec.phase==Phase::Saved?"Saved to SD":!can?"Wait for an idle roaster":"Off  /  Ready for one roast";
 lv_label_set_text_fmt(recordInfo,"%s%s%s",reason,rec.name[0]?"   |   ":"",rec.name);
 lv_label_set_text(profileInfo,!sdReady?"Waiting for SD card":roast_audio::profile.valid?
  "Your examples are loaded. Comparison results go to the CSV only.":
  roast_audio::profile.invalid?"Cannot read fc_model.txt - using standard detection only.":
  "No saved examples. Use FC Review after the roast to label sounds.");
}
void refresh(lv_timer_t*){
 auto meter=rsp::view(app_now());
 xSemaphoreTake(coreMutex,portMAX_DELAY);uint64_t now=app_now();auto sec=core.elapsed(now);
 if(currentPage==24)lv_label_set_text(doorInfo,chute::doorLabelText(core.beanDoor,now));
 showRecording();
 showCrackPopup(now);
 const char* owner=core.owner==Source::Ble?(core.bleHeating?"HiBean + screen (app heat)":"HiBean + screen + web"):sourceName(core.owner);
 static std::string plottedProfile;
 if(core.assist.saved.hasProfile){auto&p=core.assist.saved.profile;std::string key=std::string(p.id)+":"+std::to_string(p.revision);if(key!=plottedProfile){plottedProfile=key;referenceSamples.clear();referenceSamples.reserve(p.count);for(size_t i=0;i<p.count;i++){auto&q=p.points[i];referenceSamples.push_back({q.sec,q.bt,NAN,uint8_t(q.heat),uint8_t(q.fan)});}referenceName=p.name;}}

 if(infoText)lv_label_set_text_fmt(infoText,"LIVE STATUS\n\nControl: %s\nBean temperature: %s\nSD card: %s\n\nRelease INFO to close",owner,core.fresh(now)?"Live":"Missing",sdFailed?"Error":sdReady?"Ready":"Not detected");
 lv_label_set_text(status,core.assist.busy()?core.assist.message.c_str():core.notice.c_str());
 if(core.assist.calState==CalibrationState::Review&&core.assist.phaseLeft(now)){
  const unsigned left=core.assist.phaseLeft(now);
  const bool here=currentPage==18&&reviewedRun==core.assist.runId;
  lv_label_set_text_fmt(lv_obj_get_child(reviewPrompt,0),"%s %s  %02u:%02u%s",
   core.assist.calPlan.stune?"sTune":"Test",here?"review":"tap to review",left/60,left%60,
   core.assist.calPlan.stune?"\nCooling can block Verify":"");
  lv_obj_remove_flag(reviewPrompt,LV_OBJ_FLAG_HIDDEN);
 }else lv_obj_add_flag(reviewPrompt,LV_OBJ_FLAG_HIDDEN);
 if(currentPage==14&&assistSummary){
  auto &a=core.assist;
  char liveHold[96]{};
  if(a.calPlan.stune&&a.calState==CalibrationState::Baseline){
   if(std::isfinite(a.signedBaselineCMin))
    snprintf(liveHold,sizeof liveHold,"BT %+.3f C/min | need +/-%.2f | planned heat %.0f%%",
             a.signedBaselineCMin,CalibrationPlan::stuneBaselineLimit,a.calPlan.heat);
   else snprintf(liveHold,sizeof liveHold,"Measuring BT drift | need +/-%.2f C/min | planned heat %.0f%%",
                 CalibrationPlan::stuneBaselineLimit,a.calPlan.heat);
  }else if(a.calPlan.stune&&(a.calState==CalibrationState::Step||a.calState==CalibrationState::Observe))
   snprintf(liveHold,sizeof liveHold,"Reviewed %.0f%% | pulse command %u%% | keep empty and supervise",
            a.calPlan.heat,unsigned(a.pulse.level));
  if(a.calState==CalibrationState::Verify&&a.verificationPeak>0)
   snprintf(liveHold,sizeof liveHold,"Verification peak %.1f C | Stop above %.0f C | Keep supervising",a.verificationPeak,a.calPlan.verifyLimit());
  lv_label_set_text_fmt(assistSummary,"%s | %s\n%.86s\n%s: %s | %lu s elapsed | %lu s left in phase\nBT %.1f C | heat %u%% | fan %u%%\n%.88s\n%s",
   a.saved.hasProfile?a.saved.profile.name:"No staged profile",profileStateName(a.profileState),
   a.message.c_str(),a.calPlan.stune?"sTune PI (test)":"Test",calibrationStateName(a.calState),(unsigned long)(a.elapsedMs(now)/1000),(unsigned long)a.phaseLeft(now),
   core.temp,core.heat,core.fan,a.failures.empty()?(liveHold[0]?liveHold:a.calState==CalibrationState::Review?"Open Review / results to confirm verification. Heat stays off until then.":"CHARGE stays manual. Start profile is separate."):a.failures.front().c_str(),
   a.persistFailed?"Save failed - retry while idle":a.persistDirty?"Saving...":a.candidateSaved?"Verified candidate saved.":
   a.canSave()?(a.saved.presetCount<a.saved.presets.size()?"Verified and cooled. Save separately to apply.":"Verified. Preset library full. Nothing saved."):
   a.reviewExpired?"Review expired. No verification or save.":"");
  if(!a.calBusy()&&(core.running||(a.arc.loaded&&!a.reviewExpired&&!a.canSave()))){
   const auto &x=a.arc;
   char predictions[116]{},target[64]{};
   if(std::isfinite(x.bt30))std::snprintf(predictions,sizeof predictions,"+30 s   BT %.1f C   RoR %.1f C/min",x.bt30,x.ror30);
   if(std::isfinite(x.target30)&&std::isfinite(x.bt30))std::snprintf(target,sizeof target,"   Target %.1f C   Gap %+.1f C",x.target30,x.bt30-x.target30);
   lv_label_set_text_fmt(assistSummary,"%.38s | %s\nARC %s  |  %s\n%s%s\nBT %.1f C   Heat %u%%   Fan %u%%   ARC trim H %d   F %d\n%s\n%.82s",
    a.saved.hasProfile?a.saved.profile.name:"Manual",profileStateName(a.profileState),
    x.modeName(),x.reason,predictions,target,core.temp,core.heat,core.fan,x.heatDelta,x.fanDelta,
    x.loaded?(x.model.dual?"Heat + fan model loaded":"Heat model loaded"):"No ARC model loaded",
    x.mode==Arc::Observe?"Start profile uses standard control. Choose ARC on web.":"Manual adjustment pauses ARC. Resume uses standard control.");
  }
  if(a.canSave()&&a.saved.presetCount<a.saved.presets.size())lv_obj_remove_state(saveTest,LV_STATE_DISABLED);
  else lv_obj_add_state(saveTest,LV_STATE_DISABLED);
 }
 if(currentPage==18&&verifySummary){
  auto &a=core.assist;auto &p=a.calPlan;auto &fit=a.fit;
  const bool ready=reviewedRun&&a.runId==reviewedRun&&a.canVerify(core,now);
  // Show the candidate first, including when Review starts on this page.
  if(!ready)verifyReadySince=0;
  else if(!verifyReadySince)verifyReadySince=now;
  if(ready&&now-verifyReadySince>=1000)lv_obj_remove_state(verifyButton,LV_STATE_DISABLED);
  else lv_obj_add_state(verifyButton,LV_STATE_DISABLED);
  if(a.failures.size())resultPage%=a.failures.size();else resultPage=0;
  char note[256]{};
  if(!a.failures.empty())snprintf(note,sizeof note,"%sCheck %u/%u: %s",a.reviewExpired?"Review expired. No verification or save.\n":"",resultPage+1,unsigned(a.failures.size()),a.failures[resultPage].c_str());
  else if(a.candidateReady)snprintf(note,sizeof note,"%s  Kp %.4f  Ki %.5f  Kd %.1f  b0 %.5f\n%s",
    a.verifiedCandidate?"Verified":"Provisional",a.candidate.kp,a.candidate.ki,a.candidate.kd,a.candidate.control.b0,
    ready?(p.stune?"Verify rechecks the forecast at live BT before heat. Stay and supervise.":"Verify starts heat. Keep empty and supervise."):
    a.calState==CalibrationState::Review?(a.runId!=reviewedRun?"Run changed. Tap the review banner above.":"Waiting for live BT below the band and controller checks."):
    a.candidateSaved?"Applied. Check storage in Roast Assist.":
    a.canSave()?(a.saved.presetCount<a.saved.presets.size()?"Verified and cooled. Save in Roast Assist to apply.":"Verified. Preset library full. Nothing saved."):
    "Save only after cooling to 50 C or less.");
  else snprintf(note,sizeof note,"%s",a.message.c_str());
  char prediction[112]{},measured[48]{};
  if(a.verificationPeak>0)snprintf(measured,sizeof measured," | Verification peak %.1f C",a.verificationPeak);
  if(p.stune&&a.stune.ready&&a.stunePreview.peak>0&&a.standardPreview.peak>0)
   snprintf(prediction,sizeof prediction,"Predicted peak  sTune %.1f C | Standard %.1f C",a.stunePreview.peak,a.standardPreview.peak);
  else if(p.stune&&a.fitEvaluated&&fit.predictOff>fit.errorLimit())
   snprintf(prediction,sizeof prediction,"Off RMSE %.2f C > %.2f C | export test data before retry",fit.predictOff,fit.errorLimit());
  else if(p.stune&&a.runId&&!a.fitEvaluated)
   snprintf(prediction,sizeof prediction,"Reviewed heat %.0f%% | pulse command %u%% | no model yet",p.heat,unsigned(a.pulse.level));
  else snprintf(prediction,sizeof prediction,"RMSE %.2f C | held out: heat %.2f C, off %.2f C",a.modelRmse,fit.predictOn,fit.predictOff);
  lv_label_set_text_fmt(verifySummary,"Run %lu | %s | BT %.1f C | %lu s left in phase\n"
   "Baseline %.1f C | peak %.1f C | after heat off %.1f C\n"
   "Diagnostic K %.3f | tau %.1f s | delay %.1f s | R2 %.5f\n"
   "%s%s\n"
   "%s: %.0f +/- %.0f C for %u s | verification max %u s\n"
   "Fan %.0f%% | heat cap %.0f%% | trip above %.0f C or at %.0f C\n%s",
   (unsigned long)a.runId,calibrationStateName(a.calState),core.temp,(unsigned long)a.phaseLeft(now),
   a.baselineTemp,a.peak,a.offPeak,a.modelGain,a.modelTau,a.modelDelay,a.modelR2,prediction,measured,
   calibrationLabel(p),p.verifyTarget,p.band,unsigned(p.dwellSeconds),unsigned(p.verify),
   p.fan,p.heat,p.verifyLimit(),p.tempLimit,note);
 }
 if(currentPage==19){
  const bool allowed=core.meterPairingAllowed(now);
  if(meter.retrySeconds&&allowed)
   lv_label_set_text_fmt(sensorMsg,"%s Retry in %u s",meter.message,meter.retrySeconds);
  else lv_label_set_text(sensorMsg,meter.message);
  lv_label_set_text(sensorAddress,meter.device);
  const bool enabled[]={allowed&&meter.canFind,allowed&&meter.choices>1,allowed&&meter.canLink,
                        (allowed&&!core.running&&meter.canTest)||meter.testing,meter.canDisconnect};
  for(int i=0;i<5;++i){
   if(enabled[i])lv_obj_remove_state(meterButtons[i],LV_STATE_DISABLED);
   else lv_obj_add_state(meterButtons[i],LV_STATE_DISABLED);
   lv_obj_set_style_opa(meterButtons[i],enabled[i]?LV_OPA_COVER:LV_OPA_40,0);
  }
  lv_label_set_text(lv_obj_get_child(meterButtons[3],0),meter.testing?"End check":"Live check");
  lv_label_set_text(lv_obj_get_child(meterButtons[4],0),meter.reconnecting?"Stop retry":meter.remembered?"Disconnect":"Cancel");
  auto&r=meter.reading;
  if(r.valid()){
   lv_label_set_text_fmt(senseFields[0],"%.1f",r.ag10/10.);
   lv_label_set_text_fmt(senseFields[1],"%u",unsigned(r.crack));
   lv_label_set_text_fmt(senseFields[2],"%u",unsigned(r.yellow));
   lv_label_set_text_fmt(senseFields[3],"%u mm",unsigned(r.distance));
   lv_label_set_text_fmt(senseFields[4],"%.1f",r.rate10/10.);
   lv_label_set_text_fmt(senseFields[5],"%.1f s",r.time10/10.);
  }else for(auto*o:senseFields)lv_label_set_text(o,"--");
  lv_label_set_text(sensorHint,!allowed?"Pairing paused. Finish maintenance or calibration, or clear the fault.":
   meter.reconnecting?"Stop retry forgets this meter. Use Find meter to choose another.":
   meter.remembered?(meter.savePending?"Meter saves when idle. Disconnect forgets it.":"Auto-reconnect on. Disconnect forgets this meter."):
   meter.savePending?"Meter released. Forgetting completes when idle.":
   meter.canLink?"Select your meter, then tap Connect meter.":
   core.running?"Connect anytime. Color logging joins the current roast.":
   core.preheating?"Pair during preheat. Color logging starts at CHARGE.":
   "Close COFFLOL and Artisan first. Find the meter, then connect.");
 }
 if(currentPage==3&&networkLabel)lv_label_set_text_fmt(networkLabel,"%s | Mode: %s\nHome: %s\nHotspot: %s  |  http://192.168.4.1\nHotspot password: %s",networkStatus.c_str(),owner,networkAddress.empty()?"Not connected":networkAddress.c_str(),networkAP?networkAPName.c_str():"Off",networkPassword.c_str());
 if(currentPage==22){
  const auto &s=probe::state;const auto &r=s.last;
  if(drewActive!=s.active||drewReady!=s.wizard.ready()||drewEnd!=s.wizard.finished())pendingRender=true;
  bool late=s.active&&s.total&&now-r.tick>2500;
  const float v[3]={r.ntc.bt,r.pt.c,r.delta()};
  for(int i=0;i<3;++i){
   if(!late&&s.total&&std::isfinite(v[i]))lv_label_set_text_fmt(probeValues[i],i==2?"%+.2f C":"%.2f C",double(v[i]));
   else lv_label_set_text(probeValues[i],"--");
  }
  lv_label_set_text(probeStatus,s.stopping?"Finishing log...":s.message);
  if(!s.total){
   lv_label_set_text(probeQuality,"Keep CAN and RS485 disconnected. Use Standalone with outputs off.");
   lv_label_set_text(probeSummary,"The stock NTC stays on its original input. Only the PT100 uses the MAX31865.");
   lv_label_set_text(probeFile,"Web dashboard  /  Probe log    -    live graph and CSV download");
  }else{
   char raw[48]="--",ohms[48]="--";
   if(!late&&r.ntc.seq&&r.rx!=probe::Code::OldRX)snprintf(raw,sizeof raw,"%u",r.ntc.raw());
   if(!late&&std::isfinite(r.pt.ohms))snprintf(ohms,sizeof ohms,"%.2f ohm",double(r.pt.ohms));
   lv_label_set_text_fmt(probeQuality,"%s  |  Raw %s  %s    PT100 %s  %s   0x%02X",late?"Delayed":s.active?"Latest":"Last log",
     raw,late?"":probe::label(r.rx),ohms,late?"":probe::label(r.pt.status),unsigned(r.pt.fault));
   lv_label_set_text_fmt(probeSummary,"%u / 14400 rows     %u pairs     %s      %s",s.total,s.pairs,
     late?"Waiting":r.steady?"30 steady pairs":r.paired()?"Settling":"No comparison",probe::storageName(s.storage));
   lv_label_set_text_fmt(probeFile,"%s   |   Web dashboard  /  Probe log",s.file);
  }
  if(s.active&&s.wizard.plan){
   char guide[128];s.wizard.describe(guide,sizeof guide);
   if(s.wizard.target()&&!s.stopping)lv_label_set_text_fmt(probeStatus,"Target %u C    |    %s    |    %u passed, %u skipped",s.wizard.target(),s.wizard.ready()?"Complete":"Recording",s.wizard.done,s.wizard.skipped);
   lv_label_set_text(probeFile,late?"Sample delayed. Wait for a fresh pair.":guide);
  }
 }
 if(currentPage==13)lv_label_set_text(restartSummary,app_diagnostics_text().c_str());
 if(currentPage==7){
  auto hex=[](const uint8_t*p,size_t n){std::string s;char b[4];for(size_t i=0;i<n;i++){snprintf(b,sizeof b,"%02X ",unsigned(p[i]));s+=b;}return s;};
  std::string first=hex(core.rxRecent.data(),std::min(size_t(16),core.rxRecentCount));
  std::string second=core.rxRecentCount>16?hex(core.rxRecent.data()+16,core.rxRecentCount-16):"";
  std::string bad=core.badChecksums?hex(core.rxBad.data(),11):"None captured";
  lv_label_set_text_fmt(diagnostics,"RX bytes %lu | Valid %lu | Bad checksum %lu\nFraming %lu | Parity %lu | Break %lu\nFIFO overflow %lu | Buffer full %lu\n\nLatest received bytes (oldest first):\n%s\n%s\n\nLast failed 11-byte candidate:\n%s\nChecksum expected %02X | Received %02X\nRaw %u | Rejected %lu | Packet age %lld ms",(unsigned long)core.rxBytes,(unsigned long)core.validPackets,(unsigned long)core.badChecksums,(unsigned long)core.framingErrors,(unsigned long)core.parityErrors,(unsigned long)core.breaks,(unsigned long)core.fifoOverflows,(unsigned long)core.bufferFull,first.c_str(),second.c_str(),bad.c_str(),unsigned(core.rxExpected),unsigned(core.rxBad[10]),core.rawTemp,(unsigned long)core.rejectedTemps,core.validPackets?(long long)(now-core.packetAt):-1LL);
 }
 if(currentPage<2){
  lv_label_set_text_fmt(heatLabel,"Heat %u%%",core.heat);lv_label_set_text_fmt(fanLabel,"Fan %u%%",core.fan);
  lv_label_set_text_fmt(drumLabel,"DRUM\n%s",core.drum?"ON":"OFF");lv_label_set_text_fmt(coolLabel,"COOL\n%s",core.cooling?"ON":"OFF");
  showCrack(now);
  lv_label_set_text(doorLabel,chute::doorLabelText(core.beanDoor,now));
  lv_label_set_text(lv_obj_get_child(markerButtons[0],0),chute::label());
  for(int i=0;i<6;i++){if(i==FCs)continue;bool marked=core.events[i]>=0;if(markerState[i]==int(marked))continue;markerState[i]=int(marked);lv_obj_set_style_border_width(markerButtons[i],marked?3:1,0);lv_obj_set_style_border_color(markerButtons[i],lv_color_hex(marked?colors().other:colors().accent),0);}
  const float viewT=core.temp,viewR=core.ror;
  if(core.fresh(now))lv_label_set_text_fmt(primary[0],"%s %.1f %s","BT",displayF?viewT*1.8f+32:viewT,displayF?"F":"C");else lv_label_set_text(primary[0],"BT --");
  if(std::isfinite(viewR))lv_label_set_text_fmt(primary[1],"RoR %.1f",displayF?viewR*1.8f:viewR);else lv_label_set_text(primary[1],"RoR --");
  lv_label_set_text_fmt(primary[2],"%02u:%02u",unsigned(sec/60),unsigned(sec%60));
 }
 if(preheatLabel){
  auto seconds=core.warmup.remaining(now);
  if(newBatchNeeded())lv_label_set_text(preheatLabel,"NEW ROAST");
  else if(seconds)lv_label_set_text_fmt(preheatLabel,"%s\n%02u:%02u",core.preheatReady?"READY":"HOLD",unsigned(seconds/60),unsigned(seconds%60));
  else if(core.preheating)lv_label_set_text_fmt(preheatLabel,"%s\n%.0f C",core.preheatReady?"READY":core.warmup.ramping?"RAMP":core.warmup.predictive?(core.preheatInBand?"HOLD":"COAST"):"PREHEAT",core.setpoint);
  else lv_label_set_text(preheatLabel,"PREHEAT");
 }
 if(currentPage==0){
  int fc=core.events[FCs],dry=core.events[Dry];unsigned dev=fc>=0?sec-fc:0;
  lv_label_set_text_fmt(progress,"%s   |   Dev %02u:%02u   |   DTR %.1f%%\nDrum %s   Cooling %s   PID %s / %.0f C",fc>=0?"Development":dry>=0?"Maillard":core.running?"Drying":"Ready",dev/60,dev%60,sec?100.f*dev/sec:0,core.drum?"ON":"OFF",core.cooling?"ON":"OFF",core.pid?"ON":"OFF",core.setpoint);
  for(int row=0;row<7;row++){int i=row==0?Charge:row-1;int t=row==1?core.turning:core.events[i];float btval=row==1?core.turningTemp:core.eventTemps[i];
   if(t<0)lv_label_set_text(eventCells[row][0],"--:--");else lv_label_set_text_fmt(eventCells[row][0],"%02d:%02d",t/60,t%60);
   if(t<0||!std::isfinite(btval))lv_label_set_text(eventCells[row][1],"--");else lv_label_set_text_fmt(eventCells[row][1],"%.1f %s",displayF?btval*1.8f+32:btval,displayF?"F":"C");
  }
 }else if(currentPage==1){
  showGauge(now);
  if(meter.reading.valid())lv_label_set_text_fmt(meterValue,"Agtron %.1f",meter.reading.ag10/10.);
  else lv_label_set_text(meterValue,!strcmp(meter.state,"off")?"RoastSense":meter.reconnecting?"Reconnecting":!strcmp(meter.state,"lost")?"Meter lost":"Agtron --");
  size_t n=std::max(size_t(2),std::min(size_t(500),std::max(core.count,referenceSamples.size())));
  uint32_t xmax=std::max(uint32_t(600),sec);if(!referenceSamples.empty())xmax=std::max(xmax,referenceSamples.back().sec);
  bool changed=graphCount!=core.count||graphSession!=core.session||graphMax!=xmax||graphReferenceCount!=referenceSamples.size()||graphReference!=referenceSamples.data()||graphReferenceName!=referenceName||graphRor!=showRor;
  if(changed){
  graphCount=core.count;graphSession=core.session;graphMax=xmax;graphReferenceCount=referenceSamples.size();graphReference=referenceSamples.data();graphReferenceName=referenceName;graphRor=showRor;
  if(lv_chart_get_point_count(chart)!=n)lv_chart_set_point_count(chart,n);
  lv_chart_set_axis_range(chart,LV_CHART_AXIS_PRIMARY_X,0,xmax);
  // Populate chart arrays before one invalidation, instead of redrawing per point.
  auto *btX=lv_chart_get_series_x_array(chart,bt),*btY=lv_chart_get_series_y_array(chart,bt);
  auto *agX=lv_chart_get_series_x_array(chart,agLine),*agY=lv_chart_get_series_y_array(chart,agLine);
  auto *rrX=lv_chart_get_series_x_array(chart,rr),*rrY=lv_chart_get_series_y_array(chart,rr);
  auto *refX=lv_chart_get_series_x_array(chart,ref),*refY=lv_chart_get_series_y_array(chart,ref);
  for(size_t i=0;i<n;i++){
   for(int k=0;k<2;k++){size_t count=k?referenceSamples.size():core.count;const Sample*s=count?&(k?referenceSamples[i*(count-1)/(n-1)]:core.samples[i*(count-1)/(n-1)]):nullptr;
    float t=s?s->temp:NAN,r=s?s->ror:NAN;
    (k?refX:btX)[i]=s?s->sec:0;(k?refY:btY)[i]=std::isfinite(t)?int(t*10):LV_CHART_POINT_NONE;
    if(!k){
     auto color=s&&rsp::history?rsp::history[i*(count-1)/(n-1)]:rsp::Reading{};
     agX[i]=s?s->sec:0;agY[i]=color.valid()?color.ag10:LV_CHART_POINT_NONE;
     rrX[i]=s?s->sec:0;rrY[i]=showRor&&std::isfinite(r)?int(r*10):LV_CHART_POINT_NONE;}
   }
  }lv_chart_refresh(chart);
  }
  for(int i=0;i<6;i++){unsigned t=xmax*i/5;lv_label_set_text_fmt(graphTicks[i],"%u:%02u",t/60,t%60);if(core.events[i]<0){lv_obj_add_flag(graphMarks[i],LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(graphTags[i],LV_OBJ_FLAG_HIDDEN);}else {lv_obj_remove_flag(graphMarks[i],LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(graphTags[i],LV_OBJ_FLAG_HIDDEN);int x=46+468.f*core.events[i]/xmax;lv_obj_set_x(graphMarks[i],x);lv_obj_set_x(graphTags[i],std::min(x,490));}}

 }else if(currentPage==20){
  storedIndex=std::clamp(storedIndex,0,std::max(0,int(storedFiles.size())-1));
  shownFile=storedFiles.empty()?"":storedFiles[storedIndex].name;
  if(!sdReady||storedFiles.empty()){
   lv_label_set_text(historyLabel,sdReady?"No files yet. Open Roast Files over Wi-Fi or use MCP.":"No SD card mounted.");
  }else{
   lv_label_set_text_fmt(historyLabel,"File %d of %u   |   %u bytes\n%s\n\nOverlay: %s",storedIndex+1,unsigned(storedFiles.size()),unsigned(storedFiles[storedIndex].bytes),shownFile.c_str(),referenceName.empty()?"None":referenceName.c_str());
  }
 }else if(currentPage==2){
  historyIndex=std::clamp(historyIndex,0,std::max(0,int(historyFiles.size())-1));
  lv_label_set_text_fmt(historyLabel,"Saved roasts: %u\n\n%s\n\nReference: %s\n\nLoad to view on Graph / overlay your current roast.\nSD files: Artisan JSON plus a recovery journal.",unsigned(historyFiles.size()),historyFiles.empty()?"No completed recordings":historyFiles[historyIndex].c_str(),referenceName.empty()?"None":referenceName.c_str());
 }else if(currentPage==6){
  lv_label_set_text_fmt(settingsLabel,"%s   |   Brightness %d%%   |   %s   |   Step %d%%   |   Graph RoR %s",themeNames[themeId],brightness,displayF?"°F":"°C",controlStep,showRor?"on":"off");
  const char *hint=orientationResult?orientationResult:"Tap an angle to preview the screen and touch controls.";
  lv_label_set_text(orientationHint,orientationAllowed()?hint:"Select Standalone and wait until the roaster is idle with all outputs off.");
 }else if(currentPage==4){
  lv_label_set_text_fmt(displaySummary,"%s  |  %d%% brightness  |  %s",themeNames[themeId],brightness,displayF?"F":"C");
  lv_label_set_text_fmt(tempSummary,"View: %s\nBT: %s\n%s","Corrected",core.fresh(now)?"Live":"Missing",core.fault?(core.faultRestartReady(now)?"Recovered - retry Heat or Start":"Fault - heat off; waiting for recovery"):"Automatic temperature checks active");
  lv_label_set_text_fmt(controlSummary,"Step %d%%   |   Filter %u",controlStep,core.filter);
  lv_label_set_text_fmt(settingsLabel,"PID %s  |  Target %.0f C",core.pid?"ON":"OFF",core.setpoint);
 }else if(currentPage==10){
  lv_label_set_text_fmt(settingsLabel,"SPEAKER   /   %s   /   Volume %d%%   /   Cat Cafe sounds and tests only\n%s",soundMuted?"Muted":"On",soundVolume,audioStatus.c_str());
  showCrack(now);
 }else if(currentPage==9){
  float values[15];controlValues(values);
  for(int i=0;i<4;i++){int n=parameterTabs[advancedTab][i];if(advancedValues[i]&&n>=0){char label[128];std::snprintf(label,sizeof label,"%s\n%.4g",parameterNames[n],values[n]);lv_label_set_text(advancedValues[i],label);}}
  updatingDropdown=true;lv_dropdown_set_selected(controlDropdown,core.control.kind);updatingDropdown=false;
  if(core.pid)lv_obj_add_state(controlDropdown,LV_STATE_DISABLED);else lv_obj_remove_state(controlDropdown,LV_STATE_DISABLED);
  lv_label_set_text(holdLabel,core.pid?"Hold OFF / heat off":"Enable temp hold");
  lv_label_set_text_fmt(settingsLabel,"%s | Target %.0f C | %s",controllerName(ControllerKind(core.control.kind)),core.setpoint,core.pid?"Turn hold off to edit settings":"Settings apply and save after each edit");
 }else if(currentPage==15){
  if(screenCal.stune&&screenCal.heat>core.pidMax)
   lv_label_set_text_fmt(settingsLabel,"Heat ceiling %.4g%%. Lower the step or set Heat ceiling in Advanced PID / ADRC first.",core.pidMax);
  else if(screenCal.stune)
   lv_label_set_text_fmt(settingsLabel,"sTune PI / PID_v1 | Empty, near room temp | Drift +/-%.2f C/min | Stop > %.0f C | Review %u min",
                        CalibrationPlan::stuneBaselineLimit,screenCal.verifyLimit(),unsigned(screenCal.review/60));
  else lv_label_set_text_fmt(settingsLabel,"%s | Empty drum, start <= 60 C | Verification stops above %.0f C",calibrationLabel(screenCal),screenCal.verifyLimit());
 }else if(currentPage==11){
  lv_label_set_text(planLabel,pickQuick?"Quick PI":pickPredict?"Predictive":pickFast?"Fast ramp: ON":"PID only");
  if(pickHold)lv_label_set_text_fmt(minutesLabel,"Hold %d min",pickHold);
  else lv_label_set_text(minutesLabel,"No timer");
  if(core.cooling){lv_obj_add_flag(startHeatBtn,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(finishCoolBtn,LV_OBJ_FLAG_HIDDEN);}
  else{lv_obj_remove_flag(startHeatBtn,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(finishCoolBtn,LV_OBJ_FLAG_HIDDEN);}
  if(core.preheating)lv_obj_remove_flag(cancelHeatBtn,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(cancelHeatBtn,LV_OBJ_FLAG_HIDDEN);
  if(pickFast&&core.pidMax<80&&!core.cooling&&!core.pid&&!core.running&&!core.assist.busy())
   lv_obj_remove_flag(ceilingBtn,LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(ceilingBtn,LV_OBJ_FLAG_HIDDEN);
  char msg[232];
  std::snprintf(msg,sizeof msg,"%s   |   %.0f%% max   |   Fan %.0f%%+\n%s\n%s",controllerName(ControllerKind(core.control.kind)),pickFast?std::min(80.f,core.pidMax):core.pidMax,core.control.preheatFan,
   core.cooling?"Finish cooling before starting heat.":pickQuick?"180-210 C | CHARGE turns heat off":pickFast&&core.pidMax<80?"80% ramp limited by Heat ceiling.":"CHARGE keeps heat, switches to manual.",
   pickHold?"Timer starts at READY, then cools.":"Only the overall preheat limit applies.");
  lv_label_set_text(settingsLabel,msg);
 }

 xSemaphoreGive(coreMutex);
}
void controls(){
 panel(566,0,226,334);
 heatLabel=text(body,"",578,8,204,28);button(body,"-",578,43,98,0,false,58);button(body,"+",684,43,98,1,false,58);
 fanLabel=text(body,"",578,108,204,28);button(body,"-",578,143,98,2,false,58);button(body,"+",684,143,98,3,false,58);
 auto*d=button(body,"DRUM",578,211,98,4,false,60);drumLabel=lv_obj_get_child(d,0);
 auto*c=button(body,"COOL",684,211,98,5,false,60);coolLabel=lv_obj_get_child(c,0);
 button(body,"STOP + COOL",578,279,204,6,true,48);
 const char*labels[]={"CHARGE","DRY\nEND","FC\nSTART","FC\nEND","SC\nSTART","DROP"};
 auto*preheat=button(body,"PREHEAT",6,348,94,400,false,60);preheatLabel=lv_obj_get_child(preheat,0);lv_obj_set_style_text_font(preheatLabel,&lv_font_montserrat_14,0);
 doorLabel=lv_obj_get_child(button(body,"DOOR",105,348,94,2700,false,60),0);
 lv_obj_set_style_text_font(doorLabel,&lv_font_montserrat_14,0);
 for(int i=0;i<6;i++)markerButtons[i]=button(body,labels[i],204+i*99,348,94,200+i,i==5,60);
 if(themeId==3){
  auto*cat=lv_image_create(body);lv_image_set_src(cat,catImage());lv_image_set_pivot(cat,0,0);lv_image_set_scale(cat,146);lv_obj_set_pos(cat,122,328);lv_obj_remove_flag(cat,LV_OBJ_FLAG_CLICKABLE);
  catPaw=lv_obj_create(body);lv_obj_remove_style_all(catPaw);lv_obj_set_pos(catPaw,142,350);lv_obj_set_size(catPaw,22,13);lv_obj_set_style_radius(catPaw,7,0);lv_obj_set_style_bg_color(catPaw,lv_color_hex(0xffe3b2),0);lv_obj_set_style_bg_opa(catPaw,255,0);lv_obj_set_style_border_width(catPaw,1,0);lv_obj_set_style_border_color(catPaw,lv_color_hex(0x80502b),0);lv_obj_remove_flag(catPaw,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(catPaw,LV_OBJ_FLAG_SCROLLABLE);
 }
 for(int i=0;i<3;i++)primary[i]=text(body,"",10+i*184,4,180,i==2?28:28);
 micBadge=text(body,"",481,10,78,14);
 lv_obj_set_style_text_align(micBadge,LV_TEXT_ALIGN_CENTER,0);
 lv_obj_set_style_text_color(micBadge,lv_color_hex(colors().other),0);
}
void render(){
 hideCrackPopup();
 graphCount=SIZE_MAX;graphReferenceCount=SIZE_MAX;for(auto&m:markerState)m=-1;
 hideInfo();assistSummary=nullptr;catPaw=nullptr;preheatLabel=nullptr;controlDropdown=nullptr;holdLabel=nullptr;for(auto&v:advancedValues)v=nullptr;auto*root=lv_screen_active();lv_obj_clean(root);lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);lv_obj_set_style_bg_color(root,lv_color_hex(colors().bg),0);lv_obj_set_style_text_color(root,lv_color_hex(colors().text),0);lv_obj_set_style_text_font(root,&lv_font_montserrat_16,0);
 // The graph is the default Roast tab; Details preserves the full milestone table.
 const int nav[]={1,0,2,3,4};for(int i=0;i<5;i++){auto*b=button(root,pages[nav[i]],8+i*130,4,122,100+nav[i],false,44);if(currentPage==nav[i])lv_obj_set_style_border_width(b,3,0);}
 auto*info=button(root,"INFO",664,4,128,90,false,44);lv_obj_remove_flag(info,LV_OBJ_FLAG_PRESS_LOCK);lv_obj_add_event_cb(info,infoEvent,LV_EVENT_ALL,nullptr);
 infoLegend=lv_obj_get_child(info,0);
 // Temporarily cover only History and Connect. No control moves under a finger.
 reviewPrompt=button(root,"",268,2,252,523,false,48);
 lv_obj_add_flag(reviewPrompt,LV_OBJ_FLAG_HIDDEN);
 lv_obj_set_style_bg_color(reviewPrompt,lv_color_hex(0xffc857),0);
 lv_obj_set_style_text_color(lv_obj_get_child(reviewPrompt,0),lv_color_hex(0x241700),0);
 body=lv_obj_create(root);lv_obj_remove_style_all(body);lv_obj_set_pos(body,0,54);lv_obj_set_size(body,800,408);lv_obj_remove_flag(body,LV_OBJ_FLAG_SCROLLABLE);
 if(currentPage==0){panel(8,44,550,74);panel(8,124,550,210);}
 if(currentPage<2)controls();
 if(currentPage==0){progress=text(body,"",16,50,534);text(body,"Milestone",16,132,210);text(body,"Time",250,132,100);text(body,"BT",390,132,130);
 const char*names2[]={"Charge","Turning point","Dry end","FC start","FC end","SC start","Drop"};for(int r=0;r<7;r++){text(body,names2[r],16,160+r*23,220);eventCells[r][0]=text(body,"--:--",250,160+r*23,100);eventCells[r][1]=text(body,"--",390,160+r*23,130);}}
 else if(currentPage==1){
  text(body,"C",8,48,30,14);text(body,"C/min",512,48,48,14);
  auto*legend=text(body,"BT",46,43,35);lv_obj_set_style_text_color(legend,lv_color_hex(0xe88422),0);
  legend=text(body,"RoR",87,43,43);lv_obj_set_style_text_color(legend,lv_color_hex((themeId==1||themeId==3)?0x007f78:0x39d5c4),0);text(body,"Ref",145,43,48);
  meterValue=lv_obj_get_child(button(body,"RoastSense",195,36,174,600,false,33),0);
  lv_obj_set_style_text_color(meterValue,lv_color_hex(meterTint()),0);
  button(body,"Assist",378,36,126,500,false,33);
  chart=lv_chart_create(body);lv_obj_set_pos(chart,46,72);lv_obj_set_size(chart,468,216);lv_obj_set_style_pad_all(chart,0,0);lv_obj_set_style_bg_color(chart,lv_color_hex(colors().panel),0);lv_obj_set_style_size(chart,0,0,LV_PART_INDICATOR);lv_obj_set_style_line_width(chart,3,LV_PART_ITEMS);lv_chart_set_type(chart,LV_CHART_TYPE_SCATTER);lv_chart_set_div_line_count(chart,7,6);lv_chart_set_axis_range(chart,LV_CHART_AXIS_PRIMARY_Y,0,3000);lv_chart_set_axis_range(chart,LV_CHART_AXIS_SECONDARY_Y,-300,600);
  agLine=lv_chart_add_series(chart,lv_color_hex(meterTint()),LV_CHART_AXIS_PRIMARY_Y);
  ref=lv_chart_add_series(chart,lv_color_hex((themeId==1||themeId==3)?0x777777:0x9b9b9b),LV_CHART_AXIS_PRIMARY_Y);bt=lv_chart_add_series(chart,lv_color_hex(0xe88422),LV_CHART_AXIS_PRIMARY_Y);rr=lv_chart_add_series(chart,lv_color_hex((themeId==1||themeId==3)?0x007f78:0x39d5c4),LV_CHART_AXIS_SECONDARY_Y);
  for(int i=0;i<7;i++){char b[12];snprintf(b,sizeof b,"%d",300-50*i);text(body,b,3,65+i*36,40,14);snprintf(b,sizeof b,"%d",60-15*i);text(body,b,519,65+i*36,40,14);}
  const char*tags[]={"CH","DE","FCs","FCe","SCs","DR"};for(int i=0;i<6;i++){graphTicks[i]=text(body,"",36+i*94,292,62,14);graphMarks[i]=lv_obj_create(body);lv_obj_remove_style_all(graphMarks[i]);lv_obj_set_pos(graphMarks[i],46,72);lv_obj_set_size(graphMarks[i],1,216);lv_obj_set_style_bg_color(graphMarks[i],lv_color_hex(colors().accent),0);lv_obj_set_style_bg_opa(graphMarks[i],LV_OPA_50,0);graphTags[i]=text(body,tags[i],46,75+(i%2)*19,40,14);}
  fcPercent=text(body,"",12,318,108);
  fcTrack=lv_obj_create(body);lv_obj_remove_style_all(fcTrack);lv_obj_set_pos(fcTrack,168,322);lv_obj_set_size(fcTrack,230,12);
  lv_obj_set_style_bg_color(fcTrack,lv_color_hex(colors().text),0);lv_obj_set_style_bg_opa(fcTrack,LV_OPA_20,0);lv_obj_set_style_radius(fcTrack,6,0);
  lv_obj_remove_flag(fcTrack,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(fcTrack,LV_OBJ_FLAG_SCROLLABLE);
  fcFill=lv_obj_create(fcTrack);lv_obj_remove_style_all(fcFill);lv_obj_set_size(fcFill,230,12);
  lv_obj_set_style_bg_opa(fcFill,LV_OPA_COVER,0);lv_obj_set_style_radius(fcFill,6,0);
  lv_obj_remove_flag(fcFill,LV_OBJ_FLAG_CLICKABLE);lv_obj_remove_flag(fcFill,LV_OBJ_FLAG_SCROLLABLE);
  fcTiming=text(body,"",401,318,155);lv_obj_set_style_text_align(fcTiming,LV_TEXT_ALIGN_RIGHT,0);
 }else if(currentPage==2){historyLabel=text(body,"Loading",20,5,760);button(body,"Previous",20,245,130,30);button(body,"Next",165,245,130,31);button(body,"Load reference",310,245,180,32);button(body,"Clear overlay",505,245,160,33);button(body,"Refresh SD list",20,300,180,34);button(body,"New roast details",220,300,190,40);}
 else if(currentPage==3){
 text(body,"CONTROL & NETWORK",20,4,760,28);
 button(body,"Standalone",20,44,236,300);button(body,"HiBean BLE",276,44,236,301);button(body,"Artisan USB",532,44,248,302);
 button(body,"RoastSense",20,102,236,600);button(body,"Artisan Wi-Fi",276,102,236,304);button(body,"Hotspot on / off",532,102,248,305);
 networkLabel=text(body,"",20,164,760,16);
 text(body,"HiBean BLE: adjust heat and fan here or in CUBEAN_ESP32.\nLosing HiBean while it controls heat starts cooling.\nArtisan still requires a live link.",20,285,530,14);
 button(body,"Roast Files",554,279,226,610);
 }
 else if(currentPage==20){
  text(body,"Roast Files",20,0,450,28);
  button(body,"Refresh",575,0,205,614);
  historyLabel=text(body,"Loading files...",20,64,760,18);
  text(body,"Overlay reads a Cubean v2 curve on the graph. Other JSON files stay in storage.",20,215,760,16);
  button(body,"Previous",20,270,155,611);button(body,"Next",187,270,140,612);
  button(body,"Load overlay",339,270,212,613);button(body,"Clear overlay",563,270,217,33);
 }
 else if(currentPage==19){
  text(body,"RoastSense Pro",14,0,445,28);
  sensorAddress=text(body,"",524,6,258);
  sensorMsg=text(body,"",16,40,768);
  const char*labels[]={"AGTRON","CRACK SIGNAL","YELLOW SIGNAL","DISTANCE","COLOR RoR","METER TIME"};
  for(int i=0;i<6;++i){
   int x=12+260*(i%3),y=68+76*(i/3);
   panel(x,y,252,70);text(body,labels[i],x+12,y+7,228,14);
   senseFields[i]=text(body,"--",x+12,y+27,228,28);
   if(i==0)lv_obj_set_style_text_color(senseFields[i],lv_color_hex(meterTint()),0);
  }
  const char*actions[]={"Find meter","Next","Connect meter","Live check","Disconnect"};
  for(int i=0;i<5;i++)meterButtons[i]=button(body,actions[i],12+156*i,224,148,601+i,false,58);
  sensorHint=text(body,"",16,300,766,16);
 }
 else if(currentPage==4){
  panel(8,0,384,162);panel(408,0,384,162);panel(8,170,384,166);panel(408,170,384,166);
  text(body,"DISPLAY",20,10,350);displaySummary=text(body,"",20,38,350,14);
  button(body,"Theme",20,64,164,11);button(body,"Display options",196,64,184,44);button(body,"Idle preview",20,115,174,51,false,38);button(body,"Sound",204,115,176,73,false,38);
  text(body,"TEMPERATURE",420,10,350);tempSummary=text(body,"",420,38,350);
  text(body,"Temperature is checked before heating.\nAfter a fault, heat waits for your input.",420,108,350,14);
  text(body,"ROAST CONTROLS",20,180,350);controlSummary=text(body,"",20,205,350,14);
  button(body,"1%",20,230,110,60,false,44);button(body,"5%",140,230,110,61,false,44);button(body,"10%",260,230,120,62,false,44);
  button(body,"Filter",20,282,164,43,false,44);button(body,"Batch details",196,282,184,40,false,44);
  text(body,"PID & DIAGNOSTICS",420,180,350);settingsLabel=text(body,"",420,205,350,14);
  button(body,"Advanced PID / ADRC",420,230,360,52,false,44);button(body,"Diagnostics",420,282,174,54,false,44);button(body,"Roast Assist",606,282,174,500,false,44);
  button(body,"Save settings",8,348,384,14,false,56);button(body,"STOP + COOL",408,348,384,6,true,56);
 }
 if(currentPage==22){
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  drewActive=probe::state.active;
  const auto wizard=probe::state.wizard;
  drewReady=wizard.ready();drewEnd=wizard.finished();
  xSemaphoreGive(coreMutex);
  text(body,drewActive&&wizard.plan?"PT100 TEST":"PROBE LOG",16,3,212,28);probeStatus=text(body,"",232,10,554,16);
  const char *titles[]={"NTC  /  Corrected BT","PT100  /  MAX31865","NTC minus PT100"};
  for(int i=0;i<3;++i){
   int x=8+263*i;panel(x,44,256,84);text(body,titles[i],x+13,54,232,16);
   probeValues[i]=text(body,"--",x+13,79,232,28);
  }
  probeQuality=text(body,"",16,139,770,16);probeSummary=text(body,"",16,165,770,16);
  probeFile=text(body,"",16,192,770,14);
  char leads[32],ohms[32],hz[32];
  snprintf(leads,sizeof leads,"%u-wire",probeConfig.wires);
  snprintf(ohms,sizeof ohms,"%u ohm",probeConfig.rref);
  snprintf(hz,sizeof hz,"%u Hz",probeConfig.hz);
  if(!drewActive){
   button(body,leads,8,225,124,701,false,48);button(body,ohms,140,225,134,702,false,48);
   button(body,hz,282,225,118,703,false,48);
   button(body,cn3Clear?"CN3 disconnected  /  Yes":"Confirm CN3 disconnected",408,225,384,704,false,48);
   button(body,wizardPlan==1?"Air fryer: Quick":wizardPlan==2?"Air fryer: Full":"Wizard: Off",8,282,204,707,false,54);
   text(body,replaceLog?"Save CSV first. Replace clears RAM.":wizardPlan==1?"80 / 110 / 150 C   -   Manual heat":wizardPlan==2?"18 steps   -   Skip unsupported targets":"Tap Wizard for air fryer tests.",222,298,332,14);
   button(body,replaceLog?"Replace log":"Start log",560,282,232,705,replaceLog,54);
  }else{
   if(wizard.plan){
    text(body,"Manual fryer heat only. Keep Cubean idle and CN3 disconnected.",16,238,770,16);
    if(drewEnd)text(body,"Save full CSV and target summary before a new log.",16,298,534,16);
    else if(drewReady)button(body,"Next",8,282,256,708,false,54);
    else{
     button(body,"Restart hold",8,282,256,710,false,54);
     button(body,"Skip target",272,282,256,709,false,54);
    }
   }else{
   char note[160];snprintf(note,sizeof note,"%s    /    %s    /    %s       Keep CAN and RS485 disconnected.",leads,ohms,hz);
   text(body,note,16,236,764,16);
   text(body,"Logging ends if the controller leaves idle.",16,295,528,16);
   }
   button(body,"Stop log",560,282,232,706,false,54);
  }
 }
 if(currentPage==13){text(body,"DIAGNOSTICS",16,5,370,28);button(body,"Probe log",422,0,174,700,false,44);button(body,"RX packets",610,0,174,50,false,44);restartSummary=text(body,"",16,60,768,16);}
 if(currentPage==7){text(body,"RX diagnostics | GPIO34 | TX GPIO33 | 9600 8N1",16,0,760);diagnostics=text(body,"",16,36,760,18);}
 if(currentPage==6){
  settingsLabel=text(body,"",16,10,768);
  button(body,"C / F",16,42,140,45);button(body,"Dim -10",166,42,140,46);
  button(body,"Bright +10",316,42,140,47);button(body,"Control step",466,42,140,48);
  button(body,"Graph RoR",616,42,168,49);
  panel(16,110,768,124);
  text(body,"Screen orientation",34,131,295,28);
  orientationHint=text(body,"",34,193,732,14);
  auto *normal=button(body,"Normal (0°)",346,126,198,550,false,54);
  auto *flipped=button(body,"Flipped (180°)",556,126,210,551,false,54);
  highlightOrientation(board_flipped()?flipped:normal);
  button(body,"Preview idle screen",16,246,210,51,false,50);
  text(body,"Corrected BT  /  Display, controls and logs",245,260,535,24);
 }
 if(currentPage==5){
  text(body,"Bean / batch",10,5,155);text(body,"Weight (g)",10,48,155);text(body,"Notes",10,91,155);
  auto input=[&](const char*s,int y,int max){auto*o=lv_textarea_create(body);lv_obj_set_pos(o,170,y);lv_obj_set_size(o,420,38);lv_textarea_set_one_line(o,true);lv_textarea_set_max_length(o,max);lv_textarea_set_text(o,s);lv_obj_add_event_cb(o,[](lv_event_t*e){lv_keyboard_set_textarea(keyboard,(lv_obj_t*)lv_event_get_target(e));},LV_EVENT_FOCUSED,nullptr);return o;};
  xSemaphoreTake(coreMutex,portMAX_DELAY);beanInput=input(core.beans.c_str(),0,63);char w[32];snprintf(w,sizeof w,"%.1f",core.weight);weightInput=input(w,43,8);noteInput=input(core.notes.c_str(),86,127);xSemaphoreGive(coreMutex);
  button(body,"Save details",610,5,170,42);button(body,"Cancel",610,55,170,100);
  keyboard=lv_keyboard_create(body);lv_obj_set_align(keyboard,LV_ALIGN_TOP_LEFT);lv_obj_set_pos(keyboard,10,140);lv_obj_set_size(keyboard,780,200);lv_keyboard_set_textarea(keyboard,beanInput);
 }
 if(currentPage==10){
  settingsLabel=text(body,"",16,4,768);
  button(body,"Mute / unmute",8,54,250,70);button(body,"Volume -",274,54,250,71);button(body,"Volume +",540,54,252,72);
  button(body,"Test meow",8,110,250,74);button(body,"Test rawr",274,110,250,75);button(body,"Test tone",540,110,252,76);
  panel(8,172,784,162);
  text(body,"FIRST CRACK   /   Experimental   /   Visual alert only",22,183,750);
  micToggle=button(body,"Crack assist: OFF",20,213,242,77);
  micCheck=button(body,"Check mic (10 s)",277,213,242,78);
  micReset=button(body,"Dismiss and reset",534,213,244,79);
  micLine=text(body,"",22,273,754);
  micNote=text(body,"",22,302,754,14);
  button(body,"Roast audio",275,348,250,80,false,56);
 }
 if(currentPage==24){
  text(body,"Bean Drop   /   GPIO5",18,4,550,28);
  doorInfo=text(body,"",600,4,180,16);
  text(body,"No switch. Status shows the last servo command only.",18,62,765);
  text(body,"Idle only. Close the door by hand and clear the cam before LOCK.",18,94,765);
  button(body,"LOCK",18,136,365,2701,false,60);
  button(body,"UNLOCK",405,136,365,2702,true,60);
  text(body,"Check the latch physically before confirming. DROP releases it.",18,218,765);
  button(body,"I checked the door is locked",18,257,752,2703,false,64);
  button(body,"Roast",275,348,240,101,false,56);
 }
 if(currentPage==23){
  text(body,"Roast audio",18,6,766,28);
  panel(8,54,784,198);
  recordInfo=text(body,"",24,71,748);
  text(body,"Record one roast from CHARGE to DROP. The mic can pick up nearby voices.",24,110,748);
  text(body,"Saves WAV + timing CSV on the SD card only. Allow 6 MB per minute.",24,140,748);
  text(body,"Arming turns on crack assist. Speaker sounds pause while recording.",24,170,748);
  text(body,"Arm within 30 minutes of CHARGE. Tap FC START when you hear it.",24,200,748);
  profileInfo=text(body,"",24,227,748,14);
  recordToggle=button(body,"Record next roast",8,268,384,81,false,64);
  button(body,"Back to Sound",408,268,384,73,false,64);
 }
 if(currentPage==9){
  text(body,"ADVANCED TEMPERATURE CONTROL",16,2,760,28);
  controlDropdown=lv_dropdown_create(body);lv_obj_set_pos(controlDropdown,16,44);lv_obj_set_size(controlDropdown,510,46);
  lv_dropdown_set_options(controlDropdown,"Cubean PID\nPID_v1 standard\nLADRC experimental");
  xSemaphoreTake(coreMutex,portMAX_DELAY);lv_dropdown_set_selected(controlDropdown,core.control.kind);xSemaphoreGive(coreMutex);
  lv_obj_set_style_bg_color(controlDropdown,lv_color_hex(colors().panel),0);lv_obj_set_style_text_color(controlDropdown,lv_color_hex(colors().text),0);
  lv_obj_add_event_cb(controlDropdown,[](lv_event_t*e){if(updatingDropdown)return;int choice=lv_dropdown_get_selected((lv_obj_t*)lv_event_get_target(e));xSemaphoreTake(coreMutex,portMAX_DELAY);auto cmd=changeParameter(0,choice);xSemaphoreGive(coreMutex);app_command(cmd,Source::Local);},LV_EVENT_VALUE_CHANGED,nullptr);
  auto*hold=button(body,"Enable temp hold",542,44,242,8,false,46);holdLabel=lv_obj_get_child(hold,0);
  const char*tabs[]={"PID gains","ADRC","Preheat","Limits / target"};
  for(int i=0;i<4;i++){auto*b=button(body,tabs[i],16+i*194,102,186,420+i,false,44);if(i==advancedTab)lv_obj_set_style_border_width(b,3,0);}
  for(int i=0;i<4;i++){
   int n=parameterTabs[advancedTab][i];
   if(n<0){text(body,"Experimental: enter measured b0.\nBandwidth units: rad/s.\nPID gains do not tune ADRC.",408,238,376,14);continue;}
   auto*b=button(body,"",16+(i%2)*392,160+(i/2)*72,376,430+i,false,64);advancedValues[i]=lv_obj_get_child(b,0);
  }
  settingsLabel=text(body,"",16,310,768,14);
 }
 if(currentPage==14){
  text(body,"ROAST ASSIST",16,2,270,28);button(body,"Review / results",284,0,234,523,false,46);button(body,"Calibration",530,0,254,501,false,46);
  assistSummary=text(body,"",16,58,768,16);
  button(body,"Start profile",16,214,246,510,false,54);button(body,"Pause to manual",276,214,246,511,false,54);button(body,"Resume profile",538,214,246,512,false,54);
  button(body,"Cancel test + cool",16,280,246,513,true,54);saveTest=button(body,"Save verified settings",276,280,246,514,false,54);button(body,"PID presets",538,280,246,502,false,54);
 }
 if(currentPage==15){
  const char* methods[]={"Cubean PID","Standard PID_v1","LADRC (test)","sTune PI (test)"};
  for(int i=0;i<4;++i){
   auto* choice=button(body,methods[i],16+i*194,0,186,526+i,false,44);
   if(i==(screenCal.stune?3:screenCal.kind))lv_obj_set_style_border_width(choice,3,0);
  }
  settingsLabel=text(body,"",16,52,768,14);
  for(int i=0;i<9;i++){
   char b[96];
   if(i==2)snprintf(b,sizeof b,"Heat step (5-%u%%)\n%.0f%%",screenCal.maxHeat(),screenCal.heat);
   else snprintf(b,sizeof b,"%s\n%.0f",calNames[i],calValue(i));
   button(body,b,16+(i%3)*260,86+(i/3)*64,248,530+i,false,56);
  }
  button(body,"Review and start test",16,286,768,520,false,48);
 }
 if(currentPage==17){
  text(body,"REVIEW EMPTY-DRUM TEST",16,0,768,28);
  auto &p=screenCal;char b[820];
  snprintf(b,sizeof b,"%s | EMPTY drum, supervise throughout. Start BT <= 60 C.\n"
   "Settle %u s max | %u s stable%s | heat off, drum on, fan %.0f%%\n"
   "Heat cap %.0f%% for test and saved preset. Pulse up to %u s.\n"
   "Cut at %.0f C%s. Hard ceiling %.0f C.\n"
   "%s"
   "HEAT OFF for %u s%s. Model check up to %u s.%s\n"
   "Review now when prompted. Up to %u min to confirm Verify.%s\n"
   "Hold %.0f +/- %.0f C for %u s within %u s. Stop above %.0f C.\n"
   "Cool to 50 C (up to %u s). Save separately after passing.\n"
   "Total ceiling: %u s (%u min %u s).",
   calibrationLabel(p),unsigned(p.settle),unsigned(p.baselineSeconds),p.stune?" (+/-0.15 C/min)":"",p.fan,p.heat,
   unsigned(p.stepSeconds),p.tempLimit-5,p.highStep()?" or earlier based on measured rise":"",
   p.tempLimit,p.highStep()?"Unused pulse time adds to heat-off. Need 150 s and 150 samples.\n":"",
   unsigned(p.observe),p.highStep()?" minimum":"",unsigned(p.compute),
   p.stune?" Simulated hold must pass.":"",unsigned(p.review/60),p.stune?" Cooling can block it.":"",
   p.verifyTarget,p.band,unsigned(p.dwellSeconds),unsigned(p.verify),p.verifyLimit(),unsigned(p.cool),
   unsigned(p.maxSeconds),unsigned(p.maxSeconds/60),unsigned(p.maxSeconds%60));
  text(body,b,16,49,768,16);
  char startLabel[80];
  snprintf(startLabel,sizeof startLabel,"Drum empty - Start supervised test at %.0f%% heat",p.heat);
  button(body,startLabel,16,276,768,521,false,58);
 }
 if(currentPage==18){
  text(body,"VERIFICATION / RESULTS",16,0,560,28);button(body,"Next check",592,0,192,525,false,42);
  verifySummary=text(body,"",16,54,768,16);
  button(body,"Roast Assist",16,266,180,500,false,58);
  verifyButton=button(body,"Drum empty - Verify now",208,266,342,524,false,58);
  lv_obj_add_state(verifyButton,LV_STATE_DISABLED);
  button(body,"Cancel + cool",562,266,222,513,true,58);
 }
 if(currentPage==16){
  text(body,"PID / ADRC PRESETS",16,0,768,28);xSemaphoreTake(coreMutex,portMAX_DELAY);presetIndex=std::clamp(presetIndex,0,std::max(0,int(core.assist.saved.presetCount)-1));char b[768];if(core.assist.saved.presetCount){auto&p=core.assist.saved.presets[presetIndex];snprintf(b,sizeof b,"%d / %lu: %s | revision %lu\n%s | %s | %s\nKp %.4f | Ki %.5f | Kd %.3f | b0 %.5f\nHeat ceiling %.0f%% | slew %.0f%%/s\nTested %.0f..%.0f C, fan %.0f%%",presetIndex+1,(unsigned long)core.assist.saved.presetCount,p.name,(unsigned long)p.revision,p.scope,controllerName(ControllerKind(p.control.kind)),p.verified?"empty-drum verified":"unverified",p.kp,p.ki,p.kd,p.control.b0,p.limit,p.slew,p.testedLow,p.testedHigh,p.testedFan);}else snprintf(b,sizeof b,"No saved presets. Save current settings below.\nCreate and name revisions in web Roast Assist.");xSemaphoreGive(coreMutex);text(body,b,16,56,768,16);
  button(body,"Previous",16,218,246,516,false,50);button(body,"Next",276,218,246,517,false,50);button(body,"Apply idle",538,218,246,518,false,50);
  button(body,"Save current preset",16,280,376,519,false,54);button(body,"Rollback",408,280,376,515,false,54);
 }
 if(currentPage==21){
  text(body,"Start a new roast?",20,10,750,28);
  panel(12,65,776,156);
  text(body,"This ends the current timer and clears the graph and milestones.\nAn unfinished recording closes without a DROP. Saved files stay on SD.\nHeat stops. Finish cooling before you start preheat.",32,82,738,16);
  xSemaphoreTake(coreMutex,portMAX_DELAY);
  const bool cardOk=sdReady&&!sdFailed;
  xSemaphoreGive(coreMutex);
  text(body,cardOk?"The loaded background stays available.":"SD unavailable: unsaved data will be lost.",32,181,730,16);
  button(body,"Keep current roast",16,252,361,101,false,70);
  button(body,"Confirm new roast",414,252,370,404,false,70);
 }
 if(currentPage==11||currentPage==12){
  const bool preheat=currentPage==11;
  text(body,preheat?"Preheat   /   BT target (80-220 C)":calEdit>=0?calNames[calEdit]:parameterNames[editParameter],16,0,770,28);
  auto*input=lv_textarea_create(body);lv_obj_set_pos(input,16,44);lv_obj_set_size(input,364,58);lv_textarea_set_one_line(input,true);lv_textarea_set_max_length(input,12);lv_textarea_set_accepted_chars(input,"0123456789.");
  char value[32];xSemaphoreTake(coreMutex,portMAX_DELAY);float values[15];controlValues(values);std::snprintf(value,sizeof value,"%.5g",preheat?core.preheatTarget:calEdit>=0?calValue(calEdit):values[editParameter]);xSemaphoreGive(coreMutex);lv_textarea_set_text(input,value);
  lv_obj_set_style_bg_color(input,lv_color_hex(colors().panel),0);lv_obj_set_style_text_color(input,lv_color_hex(colors().text),0);
  keyboard=lv_keyboard_create(body);lv_obj_set_align(keyboard,LV_ALIGN_TOP_LEFT);lv_obj_set_pos(keyboard,16,114);lv_obj_set_size(keyboard,364,220);lv_keyboard_set_mode(keyboard,LV_KEYBOARD_MODE_NUMBER);lv_keyboard_set_textarea(keyboard,input);
  lv_obj_set_style_bg_color(keyboard,lv_color_hex(colors().bg),0);lv_obj_set_style_bg_color(keyboard,lv_color_hex(colors().panel),LV_PART_ITEMS);lv_obj_set_style_text_color(keyboard,lv_color_hex(colors().text),LV_PART_ITEMS);
  if(preheat){targetInput=input;
   const char*presets[]={"180 C","200 C","210 C"};for(int i=0;i<3;i++)button(body,presets[i],408+i*128,44,120,410+i,false,58);
   planLabel=lv_obj_get_child(button(body,"Fast ramp: ON",408,111,178,405,false,51),0);
   button(body,"-",594,111,47,407,false,51);button(body,"+",737,111,47,408,false,51);
   minutesLabel=text(body,"",642,128,94,14);lv_obj_set_style_text_align(minutesLabel,LV_TEXT_ALIGN_CENTER,0);
   settingsLabel=text(body,"",408,171,376,14);
   startHeatBtn=button(body,"Start / update preheat",408,234,376,401,false,53);
   finishCoolBtn=button(body,"Finish cooling / COOL off",408,292,376,406,false,46);
   ceilingBtn=button(body,"Edit heat ceiling",408,292,376,409,false,46);
   cancelHeatBtn=button(body,"Cancel preheat / heat OFF",408,292,376,402,true,46);
   button(body,"New roast",271,348,246,403,false,56);
  }else{numberInput=input;
   button(body,calEdit>=0?"Use in test plan":"Apply & save",408,44,376,440,false,58);
   if(calEdit==2){
    char hint[224];
    snprintf(hint,sizeof hint,"Use a whole number from 5 to %u%%.\n%s",screenCal.maxHeat(),
     screenCal.stune?"Stay within your Heat ceiling.\nTo change it first, open Advanced\nPID / ADRC > Limits / target.\nAbove 40%, measured rise may\nend the heat step early.":"Review the test before starting.");
    text(body,hint,408,124,376,16);
   }else text(body,editCeiling?"Saved ceiling for all automatic heat.\n80 allows the full fast ramp.\nA lower setting limits the ramp.\nSaving never starts heat.":calEdit>=0?"Edit the proposed test limit.\nThis does not start heating.\nReview all limits before Start.":editParameter==7?"b0: degrees C/s per heater %.\nEstimate from a measured response.\n0 leaves ADRC unconfigured.":editParameter==8||editParameter==9?"Bandwidth in radians/second.\nObserver must be at least as fast\nas control bandwidth.":editParameter==14?"Target temperature in Celsius.\nChanging the target does not\nstart heating.":"Changes apply to the selected\ncontroller and save on the device.\nTurn temperature hold off first.",408,124,376,16);
   button(body,"Cancel edit",408,280,376,441,false,54);
  }
 }
 if(currentPage>=2&&currentPage!=4){button(body,(currentPage==19||currentPage==20)?"Back to Connect":(currentPage==11||currentPage==21)?"Back to roast":currentPage==12?(editCeiling?"Back to preheat":"Back to advanced"):"Back to settings",8,348,250,(currentPage==19||currentPage==20)?103:(currentPage==11||currentPage==21)?101:currentPage==12?441:53,false,56);button(body,"STOP + COOL",532,348,260,6,true,56);}
 status=text(root,"",10,464,780,14);lv_label_set_long_mode(status,LV_LABEL_LONG_DOT);lv_obj_set_height(status,16);refresh(nullptr);
}
}
void uiService(lv_timer_t*){
 chute::poll();
 if(xSemaphoreTake(coreMutex,0)==pdTRUE){
  const auto now=app_now();
  chute::serviceDoor(core.beanDoor,core.releaseAt,now);
  chute::serviceLoad(core.chuteAllowed(now),core.takeChuteRequest(now));
  crack::pressure=chute::online() ? crack::Pressure{uint64_t(chute::seen),chute::latest.pa}
                                   : crack::Pressure{};
  xSemaphoreGive(coreMutex);
 }
#ifdef ESP_PLATFORM
 boot_ui_ready();
#endif
 serviceOrientation();
 if(pendingRender){pendingRender=false;render();displayDirty=false;lastRefresh=lv_tick_get();return;}
 if(displayDirty||uint32_t(lv_tick_get()-lastRefresh)>=250){displayDirty=false;lastRefresh=lv_tick_get();refresh(nullptr);}
}
void ui_start(){render();refreshTimer=lv_timer_create(uiService,20,nullptr);lv_timer_create(idleTick,50,nullptr);}

void obs_restore_chute(){ chute::restorePreviousPairing(); }
