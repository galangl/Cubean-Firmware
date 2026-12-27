#pragma once
#include "controllers.hpp"
#include "thermal_response.hpp"
#include "vendor/stune/direct_ip.hpp"
#include "stune_preview.hpp"
#include "arc.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace cubean {
inline bool finiteRange(float v,float lo,float hi){return std::isfinite(v)&&v>=lo&&v<=hi;}
inline bool terminated(const char*s,size_t n){return std::memchr(s,0,n)!=nullptr;}
struct ProfilePoint{uint32_t sec=0;float bt=0,heat=0,fan=30;};
struct RoastProfile{
 uint32_t schema=1,revision=1,count=0,trackAfter=90,maxSeconds=900;
 char id[65]{},name[65]{},context[129]{};
 float weight=0,heatLimit=70,trim=10,fanMinimum=30,tempLimit=230;
 std::array<ProfilePoint,64> points{};
 bool valid()const{
  if(schema!=1||!revision||count<2||count>points.size()||!terminated(id,sizeof id)||!id[0]||!terminated(name,sizeof name)||!name[0]||!terminated(context,sizeof context)||!finiteRange(weight,0,5000)||trackAfter<30||trackAfter>300||maxSeconds<60||maxSeconds>3600||!finiteRange(heatLimit,1,100)||!finiteRange(trim,0,20)||(!finiteRange(fanMinimum,10,100)||std::floor(fanMinimum)!=fanMinimum)||!finiteRange(tempLimit,80,240)||points[0].sec!=0||points[count-1].sec>maxSeconds||points[count-1].sec<=trackAfter)return false;
  for(size_t i=0;i<count;i++){auto&p=points[i];if((i&&p.sec<=points[i-1].sec)||!finiteRange(p.bt,1,220)||p.bt>=tempLimit||!finiteRange(p.heat,0,heatLimit)||!finiteRange(p.fan,fanMinimum,100))return false;}return true;
 }
 ProfilePoint at(uint32_t sec)const{
  if(!count)return {};
  if(sec<=points[0].sec)return points[0];
  for(size_t i=1;i<count;i++)if(sec<=points[i].sec){auto&a=points[i-1];auto&b=points[i];float f=float(sec-a.sec)/float(b.sec-a.sec);return {sec,a.bt+(b.bt-a.bt)*f,a.heat+(b.heat-a.heat)*f,a.fan+(b.fan-a.fan)*f};}
  return points[count-1];
 }
};
struct PidPreset{
 uint32_t schema=1,revision=1;char name[65]{"Current settings"},scope[16]{"preheat"};
 ControlSettings control;float kp=12,ki=1.5f,kd=5,limit=70,slew=10;
 float testedLow=0,testedHigh=0,testedFan=0,weight=0;bool verified=false;
 bool valid()const{return schema==1&&revision&&terminated(name,sizeof name)&&name[0]&&terminated(scope,sizeof scope)&&(!std::strcmp(scope,"preheat")||!std::strcmp(scope,"beans"))&&control.valid()&&finiteRange(kp,0,100)&&finiteRange(ki,0,100)&&finiteRange(kd,0,100)&&finiteRange(limit,1,100)&&finiteRange(slew,1,100)&&finiteRange(testedLow,0,240)&&finiteRange(testedHigh,0,240)&&testedHigh>=testedLow&&finiteRange(testedFan,0,100)&&finiteRange(weight,0,5000);}
 template<class C>static PidPreset capture(const C&c){PidPreset p;p.control=c.control;p.kp=c.kp;p.ki=c.ki;p.kd=c.kd;p.limit=c.pidMax;p.slew=c.slew;return p;}
 template<class C>void install(C&c)const{c.control=control;c.kp=kp;c.ki=ki;c.kd=kd;c.pidMax=limit;c.slew=slew;}
};
enum class ProfileState:uint8_t{Empty,Staged,Running,Paused,Ended};
inline const char* profileStateName(ProfileState s){const char*n[]={"empty","staged","running","paused","ended"};return n[int(s)];}
struct AssistPersist{
 uint32_t schema=1;RoastProfile profile;bool hasProfile=false,hasActive=false,hasPrevious=false;
 PidPreset active,previous;std::array<PidPreset,8> presets{};uint32_t presetCount=0;
 bool valid()const{if(schema!=1||presetCount>presets.size()||(hasProfile&&!profile.valid())||(hasActive&&!active.valid())||(hasPrevious&&!previous.valid()))return false;for(size_t i=0;i<presetCount;i++)if(!presets[i].valid())return false;return true;}
};
struct ManualModel {
 float gain=0,tau=0,delay=0;
 bool valid()const{
  return gain>0&&gain<30&&tau>ResponseFit::minTau&&tau<ResponseFit::maxTau&&
         delay>0&&delay<ResponseFit::maxDelay;
 }
};
struct RoastAssist{
 ManualModel manualModel{};
 bool retryModel=false;
 uint32_t historyMs=0;
 // An imported trace is historical. Keep the live clock monotonic even
 // immediately after boot, and never enter the heater step from replay.
 template<class C>std::string importTrace(C&c,uint64_t now,Trace &rows){
  CalibrationPlan p;p.selectMethod(true,1);
  if(rows.size()<1800||rows.size()>2200||canSave())return "Incomplete trace or unsaved verification";
  size_t start=0,off=0;
  float maximum=0;
  for(size_t i=0;i<rows.size();++i){
   const auto&r=rows[i];
   if(!std::isfinite(r.bt)||r.bt<0||r.bt>=p.tempLimit||r.fan!=30||r.drum!=2||
      r.ms/1000!=i)return "Check temperature, timestamps, drum and airflow";
   maximum=std::max(maximum,r.bt);
   if(r.stage==uint8_t(CalibrationState::Baseline)&&!start&&r.heat==0)continue;
   if(r.stage==uint8_t(CalibrationState::Step)&&!off&&r.heat==30){
    if(!start){if(i<60)return "Missing baseline";start=i;}continue;
   }
   if(r.stage==uint8_t(CalibrationState::Observe)&&start&&r.heat==0){
    if(!off)off=i;
    continue;
   }
   return "Unexpected calibration sequence";
  }
  if(!start||!off||start>301||rows[off-1].ms-rows[start-1].ms<600000||
     rows[off-1].ms-rows[start-1].ms>602000||rows.back().ms-rows[off-1].ms<1197000||
     rows.back().ms-rows[off-1].ms>1202000)return "Incomplete standard pulse or observation";
  // Check the original baseline without replacing the last run on failure.
  auto savedPlan=calPlan;auto oldSpan=stableSpan;auto oldN=baselineN;
  auto bt=baselineTemp,sd=baselineSd,drift=baselineDrift,slope=baselineSlope,trend=signedBaselineCMin;
  Trace prior;prior.swap(calSamples);calPlan=p;
  calSamples.assign(rows.begin(),rows.begin()+start);
  bool stable=stableBaseline()&&baselineTemp<=60;
  Pulse input{rows[start-1].ms,rows[off-1].ms,30};
  ResponseFit prepared;Problems problems;
  bool ok=stable&&prepared.prepare(rows,start,input,baselineTemp,p,problems,baselineSd);
  auto newBt=baselineTemp,newSd=baselineSd,newDrift=baselineDrift,newSlope=baselineSlope,newTrend=signedBaselineCMin;
  auto span=stableSpan;auto count=baselineN;
  prior.swap(calSamples);calPlan=savedPlan;stableSpan=oldSpan;baselineN=oldN;
  baselineTemp=bt;baselineSd=sd;baselineDrift=drift;baselineSlope=slope;signedBaselineCMin=trend;
  if(!ok)return "Recorded baseline or pulse failed validation";
  auto error=calibrate(c,p,now);
  if(!error.empty())return error;
  baselineTemp=newBt;baselineSd=newSd;baselineDrift=newDrift;baselineSlope=newSlope;signedBaselineCMin=newTrend;
  stableSpan=span;baselineN=count;stepFirst=start;pulse=input;fit=prepared;
  calSamples.assign(rows.begin(),rows.end());historyMs=rows.back().ms+1;
  peak=maximum;offPeak=0;for(size_t i=off;i<rows.size();++i)offPeak=std::max(offPeak,rows[i].bt);
  phase(CalibrationState::Fit,now,"Imported trace. Heat off. Recomputing model");
  return {};
 }
 // Only constrain a boundary fit when the early training samples independently
 // support the lag. Fit the training gain and tau without the held-out samples.
 bool constrainDelay(){
  if(!manualModel.valid()||fit.onsetDelay>0||fit.onsetCandidate<=0||
     std::fabs(fit.onsetCandidate-manualModel.delay)>2||
     (fit.train.delay!=0&&fit.full.delay!=0))return false;
  fit.onsetDelay=fit.onsetCandidate;
  fit.full=fit.train=fit.seed={};fit.pass=fit.trial=0;
  fit.index=fit.begin;fit.all=fit.training={};
  return true;
 }
 template<class C>std::string retryManual(C&c,uint64_t now,uint32_t run,ManualModel m){
  if(!m.valid()||!retryModel||run!=runId||calState!=Phase::Failed||!calPlan.stune||
     !fitEvaluated||fit.end>calSamples.size()||fit.begin>=fit.end)
   return "Need this session's failed sTune fit and a valid model";
  if(!c.canIdle()||c.armed||c.maintenance||!c.fresh(now)||c.panelLive(now)||
     c.temp>60||!(calPlan.heat<=c.pidMax))return "Wait for cool idle, healthy BT and approved heat ceiling";
  const auto reserve=calPlan.compute+calPlan.review+calPlan.verify+calPlan.cool;
  if(now<calStarted||now-calStarted>=uint64_t(calPlan.maxSeconds-reserve)*1000)
   return "Insufficient time left for verification and cooling";
  retryModel=false;manualModel=m;failures.clear();fitEvaluated=false;
  beforeCal=PidPreset::capture(c);previousSetpoint=c.setpoint;
  calClock=now;calEnded=0;++runId;
  c.clearPreheat();c.manual=0;c.fan=uint8_t(calPlan.fan);c.drum=2;c.armed=true;
  c.takeLocalControl(now,false);
  phase(Phase::Fit,now,"Checking manual model against retained trace. Heat off");
  return {};
 }
 Arc arc;
 AssistPersist saved;ProfileState profileState=ProfileState::Empty;
 CalibrationState calState=CalibrationState::Idle;CalibrationPlan calPlan;
 uint32_t profileSession=0,runId=0,manualChanges=0;uint64_t lastProfile=0,calStarted=0,phaseStarted=0,lastCalSample=0,inBand=0;
 bool internalStop=false,temporaryGains=false,verifiedCandidate=false,persistDirty=false,persistFailed=false;
 uint32_t savedRevision=0;std::string lastOperation,lastOutcome;std::string message="Prepare a profile or empty-drum test";
 PidPreset beforeCal,candidate;float previousSetpoint=180;
 StandardPid profilePid;Ladrc profileAdrc;float trimIntegral=0,prevTemp=NAN,profileSlewOutput=0;bool tracking=false;
 using Phase=CalibrationState;
 Trace calSamples;
 size_t stepFirst=0;
 Pulse pulse;
 ResponseFit fit;
 STuneResult stune;
 HoldPreview standardPreview,stunePreview;
 Problems failures;
 uint64_t calClock=0,calEnded=0;
 uint32_t stableSpan=0,baselineN=0;
 float baselineTemp=0,baselineSd=0,baselineDrift=0,baselineSlope=0;
 float signedBaselineCMin=NAN;
 bool baselineWindowReady()const{
  return stableSpan>=calPlan.baselineSeconds*1000&&baselineN>=25;
 }
 bool baselineMoving()const{
  return calPlan.stune&&baselineWindowReady()&&
     (!std::isfinite(signedBaselineCMin)||std::fabs(signedBaselineCMin)>CalibrationPlan::stuneBaselineLimit);
 }
 float peak=0,offPeak=0,verificationPeak=0;
 float minVerifyTime=0;
 bool candidateReady=false,candidateSaved=false,fitEvaluated=false,modelSupported=false;
 bool reviewExpired=false;
 // Compatibility names for existing status consumers. These are estimates, never permissions.
 float modelGain=0,modelTau=0,modelDelay=0,modelRmse=0,modelR2=0;
 bool calBusy()const{return calState==Phase::Baseline||calState==Phase::Step||calState==Phase::Observe||
     calState==Phase::Fit||calState==Phase::Review||calState==Phase::Verify||calState==Phase::Cooling;}
 bool canSave()const{return calState==Phase::Complete&&candidateReady&&verifiedCandidate&&candidate.verified&&!candidateSaved;}
 void clock(uint64_t now){if(calBusy())calClock=std::max(now,calClock);}
 uint32_t elapsedMs(uint64_t now)const{
  const auto t=calBusy()?now:calEnded;
  return historyMs+(t>calStarted?uint32_t(t-calStarted):0);
 }
 uint32_t phaseLimit()const{
  switch(calState){
   case Phase::Baseline:return calPlan.settle;
   case Phase::Step:return calPlan.stepSeconds;
   case Phase::Observe:return calPlan.observeSeconds(pulse.off-pulse.on);
   case Phase::Fit:return calPlan.compute;
   case Phase::Review:return calPlan.review;
   case Phase::Verify:return calPlan.verify;
   case Phase::Cooling:return calPlan.cool;
   default:return 0;
  }
 }
 uint32_t phaseLeft(uint64_t now)const{
  uint32_t seconds=now>phaseStarted?uint32_t((now-phaseStarted)/1000):0;
  const auto limit=phaseLimit();
  uint32_t left=limit>seconds?limit-seconds:0;
  if(calState==Phase::Review){
   // Even with delayed ticks the countdown must leave the full hold and
   // cooling reserve. The same deadline gates incoming Verify requests.
   const auto last=calPlan.maxSeconds-calPlan.verify-calPlan.cool;
   const auto used=elapsedMs(now)/1000;
   left=std::min(left,last>used?last-used:0u);
  }
  return left;
 }
 void phase(Phase state,uint64_t now,const char *label){
  calState=state;phaseStarted=now;message=label;
 }
 void finish(Phase state,const char *label){
  if(pulse.on&&!pulse.off)pulse.off=elapsedMs(calClock);
  calEnded=calClock;calState=state;message=label;
  if(state!=Phase::Complete){verifiedCandidate=candidateReady=candidate.verified=false;}
 }
 bool profileActive()const{return profileState==ProfileState::Running;}
 bool busy()const{return calBusy()||profileActive()||profileState==ProfileState::Paused;}
 template<class C>void restoreCalibration(C&c){if(temporaryGains){beforeCal.install(c);c.setpoint=previousSetpoint;temporaryGains=false;}}
 template<class C>void onStop(C&c){
  arc.unload();
  if(internalStop)return;
  if(profileActive()||profileState==ProfileState::Paused)profileState=ProfileState::Ended;
  if(calBusy()){
   restoreCalibration(c);
   if(c.fault){failures.emplace_back("Controller fault 1; require 0");finish(Phase::Failed,"Controller fault; settings restored");}
   else finish(Phase::Cancelled,"Calibration cancelled; original settings retained");
  }
 }
 template<class C>void stopHardware(C&c,bool cool){internalStop=true;c.stop(cool);internalStop=false;}
 template<class C>void manual(C&c){
  if(calBusy()){onStop(c);stopHardware(c,true);message="Manual adjustment cancelled test; heat off, cooling";}
  if(profileActive()){arc.disarm();profileState=ProfileState::Paused;c.pid=false;c.manual=c.heat;tracking=false;message="Manual adjustment; profile paused";}
  if(c.running)++manualChanges;
 }
 template<class C>std::string stage(C&c,const RoastProfile&p){if(busy()||c.running||c.heat||c.pid||c.maintenance)return "Finish current operation before replacing a profile";if(!p.valid())return "Invalid profile points, limits or metadata";saved.profile=p;saved.hasProfile=true;profileState=ProfileState::Staged;persistDirty=true;manualChanges=0;message="Profile staged; CHARGE stays manual until Start profile";return {};}
 template<class C>std::string start(C&c,uint64_t now,bool resume=false){
  auto&p=saved.profile;
  if(calBusy()||!saved.hasProfile||!p.valid()||!c.running||c.cooling||!c.controllerReady(now)||c.fault)return "Charge a roast with healthy BT and a configured controller first";
  if((resume&&profileState!=ProfileState::Paused)||(!resume&&profileState!=ProfileState::Staged))return "Profile must be staged, or explicitly resumed after a pause";
  if(resume&&profileSession!=c.session)return "The roast session changed; stage a profile again";
  if(c.elapsed(now)>=p.points[p.count-1].sec||c.elapsed(now)>=p.maxSeconds)return "Profile endpoint already passed";
  if(c.temp>=p.tempLimit||c.pidMax<p.heatLimit||c.heat>p.heatLimit)return "Review the profile temperature and heat limits against the selected preset";
  if(p.weight>0&&std::fabs(c.weight-p.weight)>std::max(5.f,p.weight*.05f))return "Batch weight differs from profile; review batch details";
  arc.disarm();c.takeLocalControl(now,false);profileSession=c.session;profileState=ProfileState::Running;c.clearPreheat();c.pid=true;c.cooling=false;c.drum=2;c.armed=true;tracking=false;lastProfile=now;profileSlewOutput=c.heat;message="Profile running locally; manual adjustments pause it";return {};
 }
 template<class C>std::string startArc(C&c,uint64_t now,Arc::Mode mode,const char*id){
  const auto&m=arc.model;
  if(!arc.loaded||!m.valid()||std::strcmp(id,m.id)||!m.matches(c)||
     !std::isfinite(c.eventTemps[0])||std::fabs(c.eventTemps[0]-m.charge)>5||
     std::fabs(saved.profile.weight-m.weight)>.05f)
   return "Check ARC model, batch name, weight and charge temperature";
  if((mode!=Arc::Heat&&mode!=Arc::Hybrid)||(mode==Arc::Hybrid&&!m.dual))
   return "No supported airflow model for hybrid control";
  if(c.control.periodMs!=1000||saved.profile.trim<=0||persistDirty||persistFailed)
   return "ARC needs a saved profile with trim and a 1000 ms controller period";
  auto error=start(c,now);
  if(error.empty()){
   arc.mode=mode;message=mode==Arc::Hybrid?"ARC heat + fan | Manual changes pause":"ARC heat | Manual changes pause";
  }
  return error;
 }
 template<class C>std::string pause(C&c){if(!profileActive())return "No profile is running";manual(c);return {};}
 template<class C>void failCalibration(C&c,const char*why){
  restoreCalibration(c);finish(Phase::Failed,why);stopHardware(c,true);
  c.notice=message+(failures.empty()?"":": "+failures.front());++c.controlRevision;
 }
 template<class C>std::string calibrate(C&c,const CalibrationPlan&p,uint64_t now){
  if(!p.valid())return "Invalid calibration limits or insufficient total time";
  if(p.stune&&!(p.heat<=c.pidMax))return "sTune step exceeds Heat ceiling. Check Limits / target or lower the step";
  if(!c.canIdle()||c.armed||c.maintenance||c.fault||!c.fresh(now)||c.panelLive(now)||c.temp>60)return "Start empty-drum calibration idle with healthy BT at or below 60 C";
  historyMs=0;retryModel=false;manualModel={};calSamples.clear();calSamples.reserve(CalibrationPlan::capacity);
  failures.clear();fit={};stune={};standardPreview={};stunePreview={};pulse={};candidate=PidPreset{};
  beforeCal=PidPreset::capture(c);previousSetpoint=c.setpoint;calPlan=p;
  calStarted=calClock=now;calEnded=0;lastCalSample=0;inBand=0;stepFirst=0;manualChanges=0;
  stableSpan=baselineN=0;baselineTemp=baselineSd=baselineDrift=baselineSlope=0;
  signedBaselineCMin=NAN;
  verifiedCandidate=temporaryGains=candidateReady=candidateSaved=fitEvaluated=modelSupported=reviewExpired=false;
  modelGain=modelTau=modelDelay=modelRmse=modelR2=verificationPeak=minVerifyTime=0;
  peak=c.temp;offPeak=0;++runId;
  c.clearPreheat();c.pid=false;c.heat=c.manual=0;c.fan=uint8_t(p.fan);c.drum=2;c.cooling=false;c.armed=true;
  c.takeLocalControl(now,false);
  phase(Phase::Baseline,now,"Settling at fixed fan; heat off. Keep empty and supervise");
  return {};
 }
 template<class C>std::string cancelCalibration(C&c){
  if(!calBusy())return "No calibration is running";
  onStop(c);stopHardware(c,true);return {};
 }
 template<class C>std::string applyPreset(C&c,const PidPreset&p){
  if(!p.valid())return "Invalid preset";
  if(!c.canIdle()||c.maintenance||c.armed)return "Turn outputs and automatic control off before applying a preset";
  // Keep the tested scope and ranges on rollback only for unchanged settings.
  // A manual edit must never inherit a previous verification.
  auto current=PidPreset::capture(c);
  const auto &old=saved.active;
  if(saved.hasActive&&current.kp==old.kp&&current.ki==old.ki&&current.kd==old.kd&&
     current.limit==old.limit&&current.slew==old.slew&&
     std::memcmp(&current.control,&old.control,sizeof current.control)==0)current=old;
  saved.previous=current;saved.hasPrevious=true;saved.active=p;saved.hasActive=true;
  p.install(c);persistDirty=true;message="Preset applied; saving; heating remains off";return {};
 }
 template<class C>std::string saveCandidate(C&c){
  if(!canSave())return "No unsaved verified calibration";
  if(saved.presetCount==saved.presets.size())return "All eight preset slots used; no settings overwritten";
  auto err=applyPreset(c,candidate);if(!err.empty())return err;
  saved.presets[saved.presetCount++]=candidate;candidateSaved=true;return {};
 }
 template<class C>std::string savePreset(C&c,const PidPreset&p){if(!p.valid()||busy()||c.running)return "Finish the operation and enter valid preset settings";size_t i=saved.presetCount<saved.presets.size()?saved.presetCount++:saved.presets.size()-1;saved.presets[i]=p;persistDirty=true;message="Preset revision saved; not applied";return {};}
 template<class C>std::string rollback(C&c){if(!saved.hasPrevious)return "No previous preset";auto previous=saved.previous;return applyPreset(c,previous);}
 template<class C>void tickProfile(C&c,uint64_t now){
  if(!profileActive()&&profileState!=ProfileState::Paused)return;
  auto&p=saved.profile;
  if(!c.running||c.session!=profileSession||c.fault||c.maintenance||!c.fresh(now)||c.panelLive(now)){profileState=ProfileState::Ended;stopHardware(c,true);message="Profile ended: roast or temperature unavailable";++c.controlRevision;return;}
  const uint32_t sec=c.elapsed(now);
  if(sec>=p.points[p.count-1].sec||sec>=p.maxSeconds||c.temp>=p.tempLimit){profileState=ProfileState::Ended;stopHardware(c,true);message=c.temp>=p.tempLimit?"Profile temperature limit; cooling":"Profile endpoint; heat off, unload beans and mark DROP";c.notice=message;++c.controlRevision;return;}
  if(profileState==ProfileState::Paused)return;
  if(now-lastProfile<uint64_t(c.control.periodMs))return;
  float dt=std::clamp(float(now-lastProfile)/1000.f,.1f,2.f);lastProfile=now;auto point=p.at(sec);c.setpoint=point.bt;c.fan=uint8_t(std::clamp(point.fan,p.fanMinimum,100.f));c.drum=2;c.pid=true;
  double desired=point.heat;
  if(sec>=p.trackAfter&&p.trim>0){
   if(!tracking){prevTemp=c.temp;trimIntegral=std::clamp(float(c.heat)-point.heat-c.kp*(point.bt-c.temp),-p.trim,p.trim);profilePid.begin(c.temp,point.bt,double(c.heat)-point.heat,c.kp,c.ki,c.kd,p.trim,int(c.control.periodMs),now,-p.trim);profileAdrc.begin(c.temp,point.bt,c.heat,c.control);tracking=true;}
   float correction=0;
   if(c.control.kind==0){float e=point.bt-c.temp,d=(c.temp-prevTemp)/dt;float i=std::clamp(trimIntegral+c.ki*e*dt,-p.trim,p.trim);float u=c.kp*e+i-c.kd*d;float lo=std::max(-p.trim,-point.heat),hi=std::min(p.trim,p.heatLimit-point.heat);if((u>=lo&&u<=hi)||(u>hi&&e<0)||(u<lo&&e>0))trimIntegral=i;correction=c.kp*e+trimIntegral-c.kd*d;prevTemp=c.temp;}
   else if(c.control.kind==1)correction=profilePid.step(c.temp,point.bt,c.kp,c.ki,c.kd,p.trim,int(c.control.periodMs),now,-p.trim);
   else correction=profileAdrc.step(c.temp,point.bt,c.heat,dt,c.control)-point.heat;
   if(!std::isfinite(correction)){profileState=ProfileState::Ended;stopHardware(c,true);c.raiseFault("Invalid profile calculation - cooling");return;}
   desired+=std::clamp(correction,-p.trim,p.trim);
   arc.correct(c,p,sec,point.heat,desired,c.fan,c.events[1]>=0,c.events[2]>=0);
  }
  const float cap=std::min(p.heatLimit,c.pidMax);desired=std::clamp(desired,0.,double(cap));
  profileSlewOutput=std::clamp(profileSlewOutput,0.f,cap);profileSlewOutput=std::clamp(desired,double(std::max(0.f,profileSlewOutput-c.slew*dt)),double(std::min(cap,profileSlewOutput+c.slew*dt)));c.heat=uint8_t(profileSlewOutput);
 }
 // Only a complete time window of different real sensor readings can start a pulse.
 // A missed one-second bucket during settling restarts the window, not the deadline.
 bool stableBaseline(){
  if(calSamples.empty())return false;
  const auto &last=calSamples.back();
  size_t first=calSamples.size()-1;
  while(first>0&&last.ms-calSamples[first].ms<calPlan.baselineSeconds*1000){
   if(calSamples[first-1].ms/1000+1!=calSamples[first].ms/1000)break;
   --first;
  }
  stableSpan=last.ms-calSamples[first].ms;baselineN=calSamples.size()-first;
  double sum=0,sq=0,sx=0,sxx=0,sxy=0;
  for(size_t i=first;i<calSamples.size();++i){
   double y=calSamples[i].bt,x=(calSamples[i].ms-calSamples[first].ms)*.001;
   sum+=y;sq+=y*y;sx+=x;sxx+=x*x;sxy+=x*y;
  }
  double mean=sum/baselineN;
  baselineTemp=mean;baselineSd=std::sqrt(std::max(0.,sq/baselineN-mean*mean));
  baselineDrift=std::fabs(last.bt-calSamples[first].bt);
  const double denom=sxx-sx*sx/baselineN;
  const double slope=baselineN>1&&denom>0?(sxy-mean*sx)/denom:0;
  baselineSlope=std::fabs(slope)*stableSpan*.001;
  // Compare a rate in C/min, independent of the selected 30–120 s window.
  // A missing bucket invalidates the reading until a full window returns.
  signedBaselineCMin=baselineWindowReady()&&denom>0?float(60*slope):NAN;
  return baselineWindowReady()&&baselineSd<=1&&baselineDrift<=2&&baselineSlope<=1&&!baselineMoving();
 }
 void baselineFailures(){
  if(stableSpan<calPlan.baselineSeconds*1000)problem(failures,"Stable window %.2f s; need >= %u s",stableSpan*.001,unsigned(calPlan.baselineSeconds));
  if(baselineN<25)problem(failures,"Baseline samples %u; need >= 25",unsigned(baselineN));
  if(baselineSd>1)problem(failures,"Baseline SD %.3f C; max 1 C",baselineSd);
  if(baselineDrift>2)problem(failures,"Baseline drift %.3f C; max 2 C",baselineDrift);
  if(baselineSlope>1)problem(failures,"Baseline trend %.3f C/window; max 1 C",baselineSlope);
 }
 void propose(){
  candidate=beforeCal;candidate.control.kind=calPlan.kind;
  candidate.control.b0=modelGain/modelTau;
  // Delay-aware PI. Cap the nominal closed-loop time for slow plants, never
  // the delay margin, and never increase the approved output or slew.
  const float lambda=std::max({30.f,std::min(90.f,modelTau*.5f),3*modelDelay});
  candidate.kp=modelTau/(modelGain*(lambda+modelDelay));
  // Cubean PID cancels proportional action at transfer (bumpless start);
  // PID_v1 instead starts with a zero integral at zero heat. Keep their
  // provisional integral times separate, with the same delay and output limits.
  const float ti=calPlan.kind==0?std::min(.8f*modelTau,1.5f*(lambda+modelDelay)):
                                 std::min(modelTau,4*(lambda+modelDelay));
  candidate.ki=candidate.kp/ti;candidate.kd=0;
  if(calPlan.stune){
   stune.baselineKp=candidate.kp;stune.baselineKi=candidate.ki;
   if(!stuneDirectIP(calSamples,fit,calPlan,baselineSd,stune,failures))return;
   candidate.kp=stune.kp;candidate.ki=stune.ki;
   if(manualModel.valid()){
    // Same NoOvershoot_PI rule as direct_ip.hpp, with the reviewed model.
    candidate.kp=(.35f/modelGain)*(modelTau/modelDelay);
    candidate.ki=1.f/(1.2f*modelTau);
   }
  }
  candidate.limit=calPlan.heat;candidate.slew=std::min(beforeCal.slew,5.f);
  candidate.control.wc=std::clamp(1/lambda,.001f,.03f);
  candidate.control.wo=std::min(.5f/(candidate.control.periodMs/1000),candidate.control.wc*5);
  candidate.control.preheatFan=calPlan.fan;
  candidate.testedLow=calPlan.verifyTarget-calPlan.band;candidate.testedHigh=calPlan.verifyTarget+calPlan.band;
  candidate.testedFan=calPlan.fan;candidate.verified=false;
  std::snprintf(candidate.name,sizeof candidate.name,"%s %.0f C / %.0f%% fan #%lu",manualModel.valid()?"Manual PI":calPlan.stune?"sTune PI (test)":"Empty drum",calPlan.verifyTarget,calPlan.fan,(unsigned long)runId);
  std::strcpy(candidate.scope,"preheat");candidate.revision=runId;
  if(!candidate.valid())problem(failures,"Unsupported Kp %.4g Ki %.4g (0..100), b0 %.5g (0.0001..10)",candidate.kp,candidate.ki,candidate.control.b0);
 }
 bool checkStune(float bt){
  if(!calPlan.stune)return true;
  auto preview=[&](float kp,float ki){
   auto predict=[&](const Estimate& plant){
    return previewHold(calPlan,plant,baselineTemp,bt,candidate.control.periodMs,candidate.slew,kp,ki);
   };
   auto result=predict(fit.full);
   if(manualModel.valid()){
    for(auto plant:{Estimate{0,modelGain,modelTau,modelDelay},fit.train}){
     const auto v=predict(plant);
     if(!std::isfinite(v.peak)||!std::isfinite(result.peak)){result.held=false;return result;}
     result.held=result.held&&v.held;result.peak=std::max(result.peak,v.peak);
    }
   }
   if(fit.onsetDelay>0&&stune.delay!=fit.full.delay){
    // sTune's moving average can register the rise later. Treat its
    // timing as a second veto, never as a substitute for the measured fit.
    auto alternate=fit.full;alternate.delay=stune.delay;
    const auto other=predict(alternate);
    result.held=result.held&&other.held;
    result.peak=std::isfinite(other.peak)?std::max(result.peak,other.peak):other.peak;
   }
   return result;
  };
  standardPreview=preview(stune.baselineKp,stune.baselineKi);
  stunePreview=preview(candidate.kp,candidate.ki);
  if(!stune.ready||!std::isfinite(stunePreview.peak)||stunePreview.peak>calPlan.verifyLimit())
   problem(failures,"sTune predicted peak %.2f C exceeds %.1f C",stunePreview.peak,calPlan.verifyLimit());
  // At high power small measurement errors can consume the remaining
  // margin. Screen the prediction using the observed noise and fit error.
  else if(calPlan.highStep()&&stunePreview.peak+std::max(2*baselineSd,fit.onRmse)>calPlan.verifyLimit())
   problem(failures,"sTune peak %.2f C too close to %.1f C for measured noise",stunePreview.peak,calPlan.verifyLimit());
  else if(!stunePreview.held)
   problem(failures,"sTune model did not hold within %u s",unsigned(calPlan.verify));
  return failures.empty();
 }
 float minimumVerify(float bt)const{
  // Optimistic earliest entry at the approved maximum command, plus the
  // reviewed continuous dwell. This is a rejection bound, not a heat command.
  float ss=baselineTemp+modelGain*calPlan.heat,low=calPlan.verifyTarget-calPlan.band;
  if(ss<=low)return INFINITY;
  return modelDelay+modelTau*std::log(std::max(1.f,(ss-bt)/(ss-low)))+calPlan.dwellSeconds;
 }
 template<class C>bool canVerify(const C&c,uint64_t now)const{
  return calState==Phase::Review&&candidateReady&&!c.maintenance&&!c.fault&&!c.running&&
   !c.heat&&!c.pid&&!c.cooling&&c.fan==calPlan.fan&&c.drum==2&&c.fresh(now)&&!c.panelLive(now)&&
   c.temp<=calPlan.verifyTarget-calPlan.band&&minimumVerify(c.temp)<=calPlan.verify&&
   now>=phaseStarted&&phaseLeft(now)>0;
 }
 template<class C>std::string verify(C&c,uint64_t now,uint32_t requested){
  if(requested!=runId||!canVerify(c,now))return "Verification blocked: review this run, live BT, time and limits";
  clock(now);
  if(!checkStune(c.temp)){
   failCalibration(c,"sTune forecast failed at current BT; cooling");
   return message;
  }
  candidate.install(c);temporaryGains=true;c.setpoint=calPlan.verifyTarget;
  c.startController(now);inBand=0;verificationPeak=c.temp;
  phase(Phase::Verify,now,"Supervised hold in progress; temporary gains only");return {};
 }
 // Only for the expanded sTune range. Estimate a continued rise over the
 // longest lag supported by the fit. This guard can only turn heat off early.
 bool highStepCutoff(float bt,uint32_t at)const{
  if(!calPlan.highStep()||stepFirst>=calSamples.size())return false;
  // Average over up to twelve seconds of real readings, with a shorter
  // starting window so a fast response can end the pulse early.
  size_t i=calSamples.size()-1;
  while(i>stepFirst&&at-calSamples[i].ms<12000)--i;
  const auto &old=calSamples[i];
  const uint32_t span=at-old.ms;
  if(span<3000)return false;
  const float rate=std::max(0.f,bt-old.bt)*1000.f/span;
  return bt+rate*ResponseFit::maxDelay>=calPlan.tempLimit-5;
 }
 template<class C>void tickCalibration(C&c,uint64_t now){
  if(!calBusy()||now<phaseStarted)return;
  clock(now);
  const uint32_t ms=elapsedMs(now);
  const uint64_t age=now-phaseStarted;
  const auto &p=calPlan;
  if(std::isfinite(c.temp))peak=std::max(peak,c.temp);
  if(calState==Phase::Observe&&std::isfinite(c.temp))offPeak=std::max(offPeak,c.temp);
  if(calState==Phase::Verify&&std::isfinite(c.temp))verificationPeak=std::max(verificationPeak,c.temp);
  if(c.fault)failures.emplace_back("Controller fault 1; require 0");
  if(c.maintenance)failures.emplace_back("Maintenance 1; require 0");
  if(!c.fresh(now))problem(failures,"Telemetry age %.3f s, BT %.2f C; require <= 3 s and finite BT",(now-c.lastRx)*.001,c.temp);
  if(c.panelLive(now))failures.emplace_back("Original panel live 1; require 0");
  if(ms>=p.maxSeconds*1000)problem(failures,"Total %.2f s; limit %u s",ms*.001,unsigned(p.maxSeconds));
  if(c.temp>=p.tempLimit)problem(failures,"BT %.3f C; must be below %.1f C",c.temp,p.tempLimit);
  if(calState==Phase::Verify&&c.temp>p.verifyLimit())
   problem(failures,"Verification peak %.3f C; max %.1f C",verificationPeak,p.verifyLimit());
  if(calState!=Phase::Cooling&&(c.drum!=2||c.fan!=p.fan||c.cooling))
   problem(failures,"Airflow fan %u%% drum %u cooling %u; require %.0f%% / 2 / 0",unsigned(c.fan),unsigned(c.drum),unsigned(c.cooling),p.fan);
  if(p.highStep()&&calState==Phase::Step&&age>=90000&&c.temp<baselineTemp+2)
   failures.emplace_back("sTune heat step has less than 2 C rise after 90 s. Check BT");
  if(calState!=Phase::Verify&&c.heat!=(calState==Phase::Step?p.heat:0))
   problem(failures,"Unexpected heat %u%%; require %.0f%%",unsigned(c.heat),calState==Phase::Step?p.heat:0.f);
  if(calState==Phase::Verify&&(!c.pid||c.heat>p.heat))
   problem(failures,"Verification PID %u, heat %u%%; require 1 and <= %.0f%%",unsigned(c.pid),unsigned(c.heat),p.heat);
  // Timestamp BT at acquisition rather than extrapolating stale readings or
  // making up missed samples. Never place a pre-transition BT in a new phase.
  bool sampled=false;
  if(c.lastRx>=phaseStarted&&c.lastRx<=now&&std::isfinite(c.temp)){
   const uint32_t at=historyMs+uint32_t(c.lastRx-calStarted);
   if(calSamples.empty()||at/1000>calSamples.back().ms/1000){
    if(calSamples.size()>=p.capacity)problem(failures,"Samples %u; capacity %u",unsigned(calSamples.size()),unsigned(p.capacity));
    else{
     calSamples.push_back({at,c.temp,c.heat,c.fan,uint8_t(calState),uint8_t(c.drum)});
     lastCalSample=c.lastRx;sampled=true;
    }
   }
  }
  if(!failures.empty()){failCalibration(c,"Calibration safety stop; heat off");return;}
  if(calState==Phase::Baseline){
   bool stable=sampled&&stableBaseline();
   if(sampled&&p.stune){
    const char* status=baselineMoving()?"BT still drifting. Heat off. Waiting for stable BT.":
                                        "Settling at fixed fan; heat off. Keep empty and supervise";
    if(message!=status)message=status;
   }
   if(age>=p.settle*1000){
    if(baselineMoving()){
     problem(failures,"BT %+.3f C/min, limit +/-%.2f. Let BT stabilize near room temp before retry.",
             signedBaselineCMin,p.stuneBaselineLimit);
    }
    problem(failures,"Settling %.1f s; limit %u s",age*.001,unsigned(p.settle));baselineFailures();
    failCalibration(c,baselineMoving()?"sTune stopped before heating":"Stable baseline not established");return;
   }
   if(stable){
    if(c.temp>60){problem(failures,"Heat start %.2f C; maximum 60 C",c.temp);failCalibration(c,"Baseline too hot");return;}
    stepFirst=calSamples.size();c.heat=uint8_t(p.heat);pulse.on=ms;pulse.level=c.heat;
    phase(Phase::Step,now,"Measuring bounded heating pulse");
   }
  }else if(calState==Phase::Step){
   const bool projected=highStepCutoff(c.temp,uint32_t(c.lastRx-calStarted));
   if(age>=p.stepSeconds*1000||c.temp>=p.tempLimit-5||projected){
    c.heat=c.manual=0;pulse.off=ms;offPeak=c.temp;
    if(p.highStep()&&(age<150000||calSamples.size()-stepFirst<150)){
     problem(failures,"%.1f s, %u samples. Need 150 s and 150 samples. Try lower heat",
             age*.001,unsigned(calSamples.size()-stepFirst));
     failCalibration(c,"sTune pulse too short. Heat off, cooling");return;
    }
    phase(Phase::Observe,now,projected?"sTune heat off early for predicted rise. Measuring decay":
          "Heat off; measuring decay at unchanged fan and drum");
   }
  }else if(calState==Phase::Observe){
   if(age>=phaseLimit()*1000){
    if(!fit.prepare(calSamples,stepFirst,pulse,baselineTemp,p,failures,baselineSd)){
     failCalibration(c,"Insufficient fixed-airflow observations");return;
    }
    phase(Phase::Fit,now,"Heat off; testing model on withheld readings");
   }
  }else if(calState==Phase::Fit){
   if(age>=p.compute*1000){
    problem(failures,"Computation %.1f s; limit %u s",age*.001,unsigned(p.compute));
    failCalibration(c,"Model computation timed out");return;
   }
   if(fit.pass<3&&!fit.advance(calSamples))return;
   if(historyMs&&!manualModel.valid()&&fit.full.found()&&fit.train.found()&&
      fit.full.delay>0&&fit.train.delay==0&&fit.onsetCandidate>0&&
      std::fabs(fit.full.delay-fit.onsetCandidate)<=4){
    // Preserve the unrestricted full fit's gain and tau. Require evidence
    // from the early training samples before fitting again at measured onset.
    manualModel={fit.full.gain,fit.full.tau,fit.onsetCandidate};
   }
   if(constrainDelay())return;
   fit.assess(calSamples,p,failures);fitEvaluated=true;
   modelGain=fit.full.gain;modelTau=fit.full.tau;modelDelay=fit.full.delay;
   modelRmse=fit.rmse;modelR2=fit.r2;
   if(!failures.empty()){
    retryModel=!historyMs&&p.stune&&!manualModel.valid();
    failCalibration(c,"Unsupported response; no candidate");return;
   }
   if(manualModel.valid()){
    auto test=fit;
    test.full={0,manualModel.gain,manualModel.tau,manualModel.delay};
    test.assess(calSamples,p,failures);
    if(!failures.empty()){failCalibration(c,"Manual model rejected by trace");return;}
    modelGain=manualModel.gain;modelTau=manualModel.tau;modelDelay=manualModel.delay;
    modelRmse=test.rmse;modelR2=test.r2;
   }
   modelSupported=true;propose();
   if(!failures.empty()){failCalibration(c,"Unsupported controller settings");return;}
   if(!checkStune(std::min(c.temp,p.verifyTarget-p.band))){
    failCalibration(c,"sTune forecast failed; settings retained");return;
   }
   candidateReady=true;phase(Phase::Review,now,"Heat off. Review the proposed settings and confirm verification.");++c.controlRevision;
  }else if(calState==Phase::Review){
   minVerifyTime=minimumVerify(c.temp);
   if(minVerifyTime>p.verify)problem(failures,"Minimum verification %.1f s; maximum %u s",minVerifyTime,unsigned(p.verify));
   if(!phaseLeft(now)){
    if(age>=p.review*1000)problem(failures,"Review %.1f s; limit %u s",age*.001,unsigned(p.review));
    else failures.emplace_back("Insufficient time for verification and cooling");
    if(c.temp>p.verifyTarget-p.band)problem(failures,"Verification start %.2f C; need <= %.2f C",c.temp,p.verifyTarget-p.band);
    if(p.stune&&age>=p.review*1000&&failures.size()==1){
     reviewExpired=true;
     failCalibration(c,"Review expired. No verification or save.");return;
    }
   }
   if(!failures.empty()){failCalibration(c,"Verification unavailable; cooling");return;}
  }else if(calState==Phase::Verify){
   if(age>=p.verify*1000){
    problem(failures,"Verification %.1f s; limit %u s",age*.001,unsigned(p.verify));
    problem(failures,"Dwell %.1f s; need %u s at %.1f +/- %.1f C",inBand?(now-inBand)*.001:0.,unsigned(p.dwellSeconds),p.verifyTarget,p.band);
    failCalibration(c,"Verification timed out; settings restored");return;
   }
   if(std::fabs(c.temp-p.verifyTarget)>p.band)inBand=0;
   else if(c.lastRx>=phaseStarted){
    if(!inBand)inBand=c.lastRx;
    if(c.lastRx-inBand>=uint64_t(p.dwellSeconds)*1000){
     restoreCalibration(c);stopHardware(c,true);
     phase(Phase::Cooling,now,"Hold passed; cooling to 50 C before Save");
    }
   }
  }else if(calState==Phase::Cooling){
   if(age>=p.cool*1000){
    problem(failures,"Cooling %.1f s; limit %u s, BT %.2f C (need <= 50)",age*.001,unsigned(p.cool),c.temp);
    failCalibration(c,"Cooling timed out; continue safe cooling");return;
   }
   if(c.temp<=50){
    stopHardware(c,false);candidate.verified=verifiedCandidate=true;
    finish(Phase::Complete,"Empty-drum hold verified; review and Save separately");++c.controlRevision;
   }
  }
 }
 template<class C>void tick(C&c,uint64_t now){
  if(c.running||arc.mode!=Arc::Observe)
   arc.update(c,now,saved.hasProfile&&profileState!=ProfileState::Ended?&saved.profile:nullptr);
  tickProfile(c,now);tickCalibration(c,now);
 }
};
}
