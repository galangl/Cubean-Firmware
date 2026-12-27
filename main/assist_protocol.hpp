#pragma once
#include "core.hpp"
#include "cJSON.h"
#include <memory>
namespace cubean {
namespace wire {
inline cJSON* get(const cJSON*j,const char*k){return cJSON_GetObjectItemCaseSensitive(j,k);}
inline bool num(const cJSON*j,const char*k,double&v,double lo,double hi,bool integer=false){auto*x=get(j,k);if(!cJSON_IsNumber(x)||!std::isfinite(x->valuedouble)||x->valuedouble<lo||x->valuedouble>hi||(integer&&std::floor(x->valuedouble)!=x->valuedouble))return false;v=x->valuedouble;return true;}
inline bool string(const cJSON*j,const char*k,char*out,size_t cap,bool empty=false){auto*x=get(j,k);if(!cJSON_IsString(x)||std::strlen(x->valuestring)>=cap||(!empty&&!x->valuestring[0]))return false;for(const unsigned char*p=(const unsigned char*)x->valuestring;*p;p++)if(*p<32)return false;std::strcpy(out,x->valuestring);return true;}
inline bool field(const cJSON*j,const char*k,float&v,double lo,double hi,bool integer=false){double n;if(!num(j,k,n,lo,hi,integer))return false;v=n;return true;}
inline bool counter(const cJSON*j,const char*k,uint32_t&v,double lo=0,double hi=UINT32_MAX){double n;if(!num(j,k,n,lo,hi,true))return false;v=n;return true;}
inline void n(cJSON*j,const char*k,double v){if(std::isfinite(v))cJSON_AddNumberToObject(j,k,v);else cJSON_AddNullToObject(j,k);}
inline void s(cJSON*j,const char*k,const char*v){cJSON_AddStringToObject(j,k,v);}
inline void b(cJSON*j,const char*k,bool v){cJSON_AddBoolToObject(j,k,v);}
inline bool profile(const cJSON*j,RoastProfile&p){
 if(!cJSON_IsObject(j)||!counter(j,"schema",p.schema,1,1)||!counter(j,"revision",p.revision,1)||!string(j,"id",p.id,sizeof p.id)||!string(j,"name",p.name,sizeof p.name)||!string(j,"context",p.context,sizeof p.context,true)||!field(j,"weight",p.weight,0,5000)||!counter(j,"trackAfter",p.trackAfter,30,300)||!counter(j,"maxSeconds",p.maxSeconds,60,3600)||!field(j,"heatLimit",p.heatLimit,1,100)||!field(j,"trim",p.trim,0,20)||!field(j,"fanMinimum",p.fanMinimum,10,100)||!field(j,"tempLimit",p.tempLimit,80,240))return false;
 auto*a=get(j,"points");int count=cJSON_GetArraySize(a);if(!cJSON_IsArray(a)||count<2||count>64)return false;p.count=count;
 for(int i=0;i<count;i++){auto*r=cJSON_GetArrayItem(a,i);if(!cJSON_IsArray(r)||cJSON_GetArraySize(r)!=4)return false;double v[4];for(int k=0;k<4;k++){auto*x=cJSON_GetArrayItem(r,k);if(!cJSON_IsNumber(x)||!std::isfinite(x->valuedouble))return false;v[k]=x->valuedouble;}if(v[0]<0||v[0]>3600||v[0]!=floor(v[0]))return false;p.points[i]={uint32_t(v[0]),float(v[1]),float(v[2]),float(v[3])};}return p.valid();
}
inline cJSON* profile(const RoastProfile&p){auto*j=cJSON_CreateObject();n(j,"schema",p.schema);n(j,"revision",p.revision);s(j,"id",p.id);s(j,"name",p.name);s(j,"context",p.context);n(j,"weight",p.weight);n(j,"trackAfter",p.trackAfter);n(j,"maxSeconds",p.maxSeconds);n(j,"heatLimit",p.heatLimit);n(j,"trim",p.trim);n(j,"fanMinimum",p.fanMinimum);n(j,"tempLimit",p.tempLimit);auto*a=cJSON_AddArrayToObject(j,"points");for(size_t i=0;i<p.count;i++){const auto&pnt=p.points[i];double v[]={double(pnt.sec),pnt.bt,pnt.heat,pnt.fan};cJSON_AddItemToArray(a,cJSON_CreateDoubleArray(v,4));}return j;}
inline cJSON* preset(const PidPreset&p){auto*j=cJSON_CreateObject();n(j,"schema",p.schema);n(j,"revision",p.revision);s(j,"name",p.name);s(j,"scope",p.scope);n(j,"kind",p.control.kind);n(j,"kp",p.kp);n(j,"ki",p.ki);n(j,"kd",p.kd);n(j,"limit",p.limit);n(j,"slew",p.slew);n(j,"period",p.control.periodMs);n(j,"b0",p.control.b0);n(j,"wc",p.control.wc);n(j,"wo",p.control.wo);n(j,"fan",p.control.preheatFan);n(j,"band",p.control.readyBand);n(j,"dwell",p.control.readySeconds);n(j,"timeout",p.control.timeoutMinutes);n(j,"testedLow",p.testedLow);n(j,"testedHigh",p.testedHigh);n(j,"testedFan",p.testedFan);n(j,"weight",p.weight);b(j,"verified",p.verified);return j;}
inline bool preset(const cJSON*j,PidPreset&p){double kind;
 if(!counter(j,"schema",p.schema,1,1)||!counter(j,"revision",p.revision,1)||!string(j,"name",p.name,sizeof p.name)||!string(j,"scope",p.scope,sizeof p.scope)||!num(j,"kind",kind,0,2,true))return false;
 p.control.kind=kind;
 if(!field(j,"kp",p.kp,0,100)||!field(j,"ki",p.ki,0,100)||!field(j,"kd",p.kd,0,100)||!field(j,"limit",p.limit,1,100)||!field(j,"slew",p.slew,1,100)||!field(j,"period",p.control.periodMs,500,2000,true)||!field(j,"b0",p.control.b0,0,10)||!field(j,"wc",p.control.wc,.001,.1)||!field(j,"wo",p.control.wo,.001,.5)||!field(j,"fan",p.control.preheatFan,10,100,true)||!field(j,"band",p.control.readyBand,.5,5)||!field(j,"dwell",p.control.readySeconds,5,120)||!field(j,"timeout",p.control.timeoutMinutes,5,60))return false;
 // Imported settings never acquire an on-device verification badge.
 p.verified=false;return p.valid();
}
inline bool plan(const cJSON*j,CalibrationPlan&p){
 const auto* option=get(j,"stune");
 if(option&&!cJSON_IsBool(option))return false;
 p.stune=cJSON_IsTrue(option);
 double kind;
 uint32_t value;
 auto fixed=[&](const char *name,uint32_t expected){return counter(j,name,value,expected,expected);};
 return fixed("settleSeconds",p.settle)&&fixed("observeSeconds",p.observe)&&
        fixed("computeSeconds",p.compute)&&counter(j,"reviewSeconds",p.review,p.defaultReview,p.extendedReview)&&
        fixed("verifySeconds",p.verify)&&fixed("coolSeconds",p.cool)&&
        counter(j,"baselineSeconds",p.baselineSeconds,30,120)&&counter(j,"stepSeconds",p.stepSeconds,180,600)&&
        counter(j,"maxSeconds",p.maxSeconds,p.overhead+180,p.maxTotal)&&
        field(j,"heat",p.heat,5,p.maxHeat(),true)&&field(j,"fan",p.fan,10,100,true)&&
        field(j,"tempLimit",p.tempLimit,100,220,true)&&field(j,"verifyTarget",p.verifyTarget,80,205,true)&&
        field(j,"band",p.band,1,3,true)&&counter(j,"dwellSeconds",p.dwellSeconds,15,90)&&
        num(j,"kind",kind,0,2,true)&&(p.kind=int(kind),p.valid());
}
inline cJSON* plan(const CalibrationPlan&p){
 auto*j=cJSON_CreateObject();n(j,"baselineSeconds",p.baselineSeconds);n(j,"stepSeconds",p.stepSeconds);
 n(j,"settleSeconds",p.settle);n(j,"observeSeconds",p.observe);n(j,"computeSeconds",p.compute);
 n(j,"reviewSeconds",p.review);n(j,"verifySeconds",p.verify);n(j,"coolSeconds",p.cool);
 n(j,"maxSeconds",p.maxSeconds);n(j,"heat",p.heat);n(j,"fan",p.fan);n(j,"tempLimit",p.tempLimit);
 n(j,"verifyTarget",p.verifyTarget);n(j,"band",p.band);n(j,"dwellSeconds",p.dwellSeconds);n(j,"kind",p.kind);b(j,"stune",p.stune);
 return j;
}
// The compact status supplies the same measurements as the export, without
// transferring samples, presets, or any candidate settings on every poll.
inline cJSON* identification(cJSON*j,const RoastAssist&a){
 auto*d=cJSON_AddObjectToObject(j,"identification");
 const auto& f=a.fit;
 b(d,"evaluated",a.fitEvaluated);b(d,"supported",a.modelSupported);
 if(a.reviewExpired)b(d,"reviewExpired",true);
 n(d,"pulsePercent",a.pulse.level);
 n(d,"signedBaselineCMin",a.signedBaselineCMin);
 if(a.calPlan.stune)n(d,"baselineLimitCMin",CalibrationPlan::stuneBaselineLimit);
 if(a.fitEvaluated){
  n(d,"rmseLimit",f.errorLimit());
  n(d,"heldHeatRmse",f.predictOn);n(d,"heldOffRmse",f.predictOff);
  n(d,"heldOffBiasC",f.offBias);
 }
 return d;
}
inline void diagnostics(cJSON*j,const RoastAssist&a){
 if(a.calPlan.stune&&a.stune.ready){
  auto* t=cJSON_AddObjectToObject(j,"stune");const auto& x=a.stune;
  n(t,"baselineKp",x.baselineKp);n(t,"baselineKi",x.baselineKi);
  n(t,"kp",x.kp);n(t,"ki",x.ki);n(t,"delay",x.delay);
  n(t,"tau",x.tau);n(t,"gain",x.gain);n(t,"seconds",x.seconds);
  n(t,"predictedPeak",a.stunePreview.peak);n(t,"baselinePeak",a.standardPreview.peak);
  b(t,"predictedHold",a.stunePreview.held);b(t,"baselineHold",a.standardPreview.held);
 }
 auto*d=identification(j,a);
 const auto &f=a.fit;
 n(d,"baselineC",a.baselineTemp);n(d,"baselineSdC",a.baselineSd);n(d,"baselineDriftC",a.baselineDrift);
 n(d,"baselineTrendC",a.baselineSlope);n(d,"baselineSamples",a.baselineN);n(d,"windowSeconds",a.stableSpan*.001);
 n(d,"heaterStartMs",a.pulse.on);n(d,"heaterOffMs",a.pulse.off);
 if(a.calPlan.highStep()&&a.pulse.off>a.pulse.on)
  n(d,"plannedOffSeconds",a.calPlan.observeSeconds(a.pulse.off-a.pulse.on));
 n(d,"peakC",a.peak);n(d,"offPeakC",a.offPeak);n(d,"minimumVerifySeconds",a.minVerifyTime);
 if(a.fitEvaluated){
  if(f.onsetDelay>0)n(d,"onsetDelaySeconds",f.onsetDelay);
  n(d,"riseC",f.rise);n(d,"elapsedAfterDelay",f.coverage);n(d,"requiredSeconds",1.5*f.full.tau);
  n(d,"heatR2",f.onR2);n(d,"heatRmse",f.onRmse);n(d,"offRmse",f.offRmse);
  n(d,"trainGain",f.train.gain);n(d,"trainTau",f.train.tau);n(d,"trainDelay",f.train.delay);
  n(d,"heldHeatFromMs",f.heldOn);n(d,"heldOffFromMs",f.heldOff);
  n(d,"tauChangePct",f.tauChange);n(d,"gainChangePct",f.gainChange);n(d,"delayChangeSeconds",f.delayChange);
 }
 n(d,"offObservedSeconds",f.offSpan);
 auto*failures=cJSON_AddArrayToObject(j,"failedChecks");
 for(const auto &why:a.failures)cJSON_AddItemToArray(failures,cJSON_CreateString(why.c_str()));
 if(a.runId&&!a.calBusy()){
  auto *terminal=cJSON_AddObjectToObject(j,"terminalCommand");
  const bool cool=a.calState!=CalibrationState::Complete;
  n(terminal,"ms",a.elapsedMs(a.calEnded));n(terminal,"heat",0);n(terminal,"fan",cool?100:0);n(terminal,"drum",cool?2:0);b(terminal,"cool",cool);
 }
}
inline bool arcModel(const cJSON*j,ArcModel&m,const char*controller){
 char kind[32]{},decoder[32]{};uint32_t schema;
 if(!controller||!*controller||!cJSON_IsObject(j)||!counter(j,"schema",schema,1,1)||
    !string(j,"kind",kind,sizeof kind)||std::strcmp(kind,"cubean-arc-1")||
    !string(j,"decoder",decoder,sizeof decoder)||std::strcmp(decoder,cubean::DecoderId)||
    !string(j,"controller",m.controller,sizeof m.controller)||std::strcmp(m.controller,controller)||
    !string(j,"id",m.id,sizeof m.id)||!string(j,"beans",m.beans,sizeof m.beans)||!cJSON_IsBool(get(j,"dual")))return false;
 auto *ids=get(j,"sources");
 if(!counter(j,"runs",m.runs,2,8)||!cJSON_IsArray(ids)||cJSON_GetArraySize(ids)!=int(m.runs))return false;
 for(int i=0;i<int(m.runs);++i){
  auto*item=cJSON_GetArrayItem(ids,i);
  if(!cJSON_IsString(item)||std::strlen(item->valuestring)!=24||std::strspn(item->valuestring,"0123456789abcdef")!=24)return false;
  for(int k=0;k<i;++k)if(!std::strcmp(item->valuestring,cJSON_GetArrayItem(ids,k)->valuestring))return false;
 }
 m.dual=cJSON_IsTrue(get(j,"dual"));
 return field(j,"weight",m.weight,1,5000)&&field(j,"charge",m.charge,1,240)&&
  field(j,"low",m.low,60,210)&&field(j,"high",m.high,70,220)&&
  field(j,"hMin",m.hMin,0,95)&&field(j,"hMax",m.hMax,5,100)&&
  field(j,"fMin",m.fMin,10,100)&&field(j,"fMax",m.fMax,10,100)&&
  field(j,"loss",m.loss,.0004,.04)&&field(j,"offset",m.offset,-4,4)&&
  field(j,"bh",m.bh,.0005,.04)&&field(j,"bf",m.bf,-.03,.03)&&
  counter(j,"lh",m.lh,2,24)&&counter(j,"lf",m.lf,0,24)&&
  counter(j,"tests",m.tests,15,3601)&&
  field(j,"rmse",m.rmse,0,2)&&field(j,"trendRmse",m.trendRmse,.05,100)&&m.valid();
}
inline cJSON* arcStatus(const Arc&a){
 auto*j=cJSON_CreateObject();s(j,"mode",a.modeName());s(j,"reason",a.reason);
 b(j,"loaded",a.loaded);b(j,"modelForecast",a.usingModel);b(j,"optimizing",a.optimizing);
 n(j,"bt15",a.bt15);n(j,"bt30",a.bt30);n(j,"bt60",a.bt60);n(j,"ror30",a.ror30);
 n(j,"target30",a.target30);n(j,"dh",a.heatDelta);n(j,"df",a.fanDelta);
 if(a.loaded){
  const auto&m=a.model;s(j,"modelId",m.id);s(j,"beans",m.beans);n(j,"weight",m.weight);n(j,"charge",m.charge);
  b(j,"dual",m.dual);n(j,"lh",m.lh);n(j,"lf",m.lf);n(j,"rmse",m.rmse);n(j,"runs",m.runs);
 }
 return j;
}
inline cJSON* status(const Core&c,uint64_t now,bool detail=false){const auto&a=c.assist;auto*j=cJSON_CreateObject();n(j,"schema",1);s(j,"profileState",profileStateName(a.profileState));s(j,"calibrationState",calibrationStateName(a.calState));s(j,"message",a.message.c_str());n(j,"manualChanges",a.manualChanges);n(j,"runId",a.runId);n(j,"calibrationSeconds",a.elapsedMs(now)*.001);n(j,"calibrationSamples",a.calSamples.size());b(j,"busy",a.busy());b(j,"canSaveCalibration",a.canSave()&&a.saved.presetCount<a.saved.presets.size());
 cJSON_AddItemToObject(j,"arc",arcStatus(a.arc));n(j,"chargeBT",c.eventTemps[0]);
 n(j,"calibrationSchema",2);n(j,"phaseRemaining",a.phaseLeft(now));n(j,"sampleCapacity",CalibrationPlan::capacity);
 b(j,"canVerify",a.canVerify(c,now));b(j,"manualModel",a.manualModel.valid());b(j,"retryModel",a.retryModel);b(j,"candidateReady",a.candidateReady);b(j,"candidateSaved",a.candidateSaved);
 b(j,"persistPending",a.persistDirty);b(j,"persistFailed",a.persistFailed);n(j,"savedRevision",a.savedRevision);s(j,"profileName",a.saved.hasProfile?a.saved.profile.name:"");s(j,"profileId",a.saved.hasProfile?a.saved.profile.id:"");n(j,"profileRevision",a.saved.hasProfile?a.saved.profile.revision:0);n(j,"target",a.saved.hasProfile?a.saved.profile.at(c.elapsed(now)).bt:0);n(j,"baseHeat",a.saved.hasProfile?a.saved.profile.at(c.elapsed(now)).heat:0);b(j,"tracking",a.tracking&&a.profileActive());s(j,"lastOperation",a.lastOperation.c_str());s(j,"lastOutcome",a.lastOutcome.c_str());
 auto*m=cJSON_AddObjectToObject(j,"model");n(m,"gain",a.modelGain);n(m,"tau",a.modelTau);n(m,"delay",a.modelDelay);n(m,"rmse",a.modelRmse);n(m,"r2",a.modelR2);n(m,"verificationPeak",a.verificationPeak);b(m,"verified",a.verifiedCandidate);
 if(!detail&&a.runId){
  auto*p=cJSON_AddObjectToObject(j,"calibrationPlan");
  b(p,"stune",a.calPlan.stune);n(p,"heat",a.calPlan.heat);n(p,"fan",a.calPlan.fan);
  n(p,"reviewSeconds",a.calPlan.review);
  identification(j,a);
 }
 if(detail){diagnostics(j,a);if(a.saved.hasProfile)cJSON_AddItemToObject(j,"profile",profile(a.saved.profile));cJSON_AddItemToObject(j,"currentPreset",preset(PidPreset::capture(c)));if(a.saved.hasActive)cJSON_AddItemToObject(j,"activePreset",preset(a.saved.active));if(a.saved.hasPrevious)cJSON_AddItemToObject(j,"previousPreset",preset(a.saved.previous));auto*ps=cJSON_AddArrayToObject(j,"presets");for(size_t i=0;i<a.saved.presetCount;i++)cJSON_AddItemToArray(ps,preset(a.saved.presets[i]));cJSON_AddItemToObject(j,"calibrationPlan",plan(a.calPlan));if(a.candidateReady)cJSON_AddItemToObject(j,"candidate",preset(a.candidate));}
 return j;
}
// A bounded, RAM-only upload. A revision change or a different transfer
// invalidates the staged rows. No actuator or preset changes on page upload.
struct ImportBuffer {
 Trace rows;std::string token;uint32_t revision=0,epoch=0;uint64_t last=0;
 std::string page(const cJSON*r,const char*key,uint32_t rev,uint32_t ep,uint64_t now){
  uint32_t offset=0;auto* block=get(r,"rows");int count=cJSON_GetArraySize(block);
  if(!counter(r,"offset",offset,0,2200)||!cJSON_IsArray(block)||count<1||count>48||
     offset+count>2200)return "Invalid page";
  if(!offset){rows.clear();token=key;revision=rev;epoch=ep;}
  if(token!=key||revision!=rev||epoch!=ep||offset!=rows.size()||(offset&&now-last>30000))
   return "Interrupted import. Select the file again";
  for(int i=0;i<count;++i){
   auto* row=cJSON_GetArrayItem(block,i);double values[6]{};
   if(!cJSON_IsArray(row)||cJSON_GetArraySize(row)!=6){token.clear();return "Invalid row";}
   for(int j=0;j<6;++j){
    auto*v=cJSON_GetArrayItem(row,j);
    if(!cJSON_IsNumber(v)||!std::isfinite(v->valuedouble)||v->valuedouble<0||
       v->valuedouble>(j?255:2200000)||(j!=1&&v->valuedouble!=std::floor(v->valuedouble))){
     token.clear();return "Invalid reading";
    }
    values[j]=v->valuedouble;
   }
   rows.push_back({uint32_t(values[0]),float(values[1]),uint8_t(values[2]),uint8_t(values[3]),uint8_t(values[4]),uint8_t(values[5])});
  }
  last=now;return {};
 }
};
// Called with the same core mutex held for state validation and application.
inline cJSON* request(Core&c,const cJSON*r,uint64_t now,bool local=false,const char*controller=nullptr){
 auto*out=cJSON_CreateObject();auto*id=get(r,"id");if(id)cJSON_AddItemToObject(out,"id",cJSON_Duplicate(id,true));char op[40]{};std::string error;bool readonly=false;
 if(!string(r,"op",op,sizeof op))error="Invalid assist operation";
 readonly=!strcmp(op,"get")||!strcmp(op,"calibrationData");
 uint32_t epoch=0,revision=0;char operation[65]{};
 bool cancel=!strcmp(op,"calibrationCancel");
 if(error.empty()&&!readonly&&!local){if(!string(r,"operationId",operation,sizeof operation))error="Operation ID required";else if(!cancel&&(!counter(r,"epoch",epoch)||!counter(r,"revision",revision)||epoch!=c.controlEpoch||revision!=c.controlRevision))error="Controls changed; read current status before adjusting";}
 if(error.empty()&&!readonly&&c.maintenance&&!cancel)error="Wait for firmware/network maintenance";
 if(error.empty()){
  static ImportBuffer upload;
  if(!strcmp(op,"tracePage")||!strcmp(op,"traceReview")){
   char key[61]{};
   if(!string(r,"transfer",key,sizeof key)||!c.canIdle()||c.armed)error="Import requires idle outputs";
   else if(!strcmp(op,"tracePage")){
    error=upload.page(r,key,revision,epoch,now);
    b(out,"ok",error.empty());if(!error.empty())s(out,"error",error.c_str());
    n(out,"received",upload.rows.size());return out;
   }else{
    uint32_t size=0;
    if(!counter(r,"count",size,1800,2200)||size!=upload.rows.size()||upload.token!=key||
       upload.revision!=revision||upload.epoch!=epoch||now-upload.last>30000||
       !cJSON_IsTrue(get(r,"emptyDrumConfirmed"))||!cJSON_IsTrue(get(r,"supervised")))
     error="Stale trace or missing confirmation";
    else {upload.token.clear();error=c.assist.importTrace(c,now,upload.rows);Trace{}.swap(upload.rows);}
   }
  }
  else if(!strcmp(op,"get")){}
  else if(!strcmp(op,"calibrationData")){
   uint32_t offset=0,run=0;
   if(get(r,"runId")&&(!counter(r,"runId",run)||run!=c.assist.runId))error="Calibration changed during export";
   else if(get(r,"offset")&&(!counter(r,"offset",offset,0,CalibrationPlan::capacity)||offset>c.assist.calSamples.size()))error="Invalid sample offset";
   else{
    auto*rows=cJSON_AddArrayToObject(out,"samples");const auto &samples=c.assist.calSamples;
    size_t end=std::min(samples.size(),size_t(offset)+180);
    for(size_t i=offset;i<end;i++){
     const auto &row=samples[i];
     double v[]={row.ms*.001,row.bt,double(row.heat),double(row.fan),double(row.stage),double(row.drum)};
     cJSON_AddItemToArray(rows,cJSON_CreateDoubleArray(v,6));
    }
    n(out,"offset",offset);b(out,"more",end<samples.size());
   }
  }
  else if(!strcmp(op,"profileStage")){auto p=std::make_unique<RoastProfile>();if(!profile(get(r,"profile"),*p))error="Invalid profile";else error=c.assist.stage(c,*p);}
  else if(!strcmp(op,"arcLoad")){
   ArcModel candidate;
   if(!c.updateAllowed(now)||!c.fresh(now))error="Load ARC while idle in Standalone with fresh BT";
   else if(!arcModel(get(r,"model"),candidate,controller)||!candidate.matches(c))
    error="Invalid ARC evidence or different controller, decoder, beans or weight";
   else {c.assist.arc.unload();c.assist.arc.model=candidate;c.assist.arc.loaded=true;
         c.assist.message="ARC model in RAM. CHARGE stays manual";}
  }
  else if(!strcmp(op,"arcUnload")){
   if(c.assist.arc.mode!=Arc::Observe)error="Pause the ARC profile before unloading";
   else {c.assist.arc.unload();c.assist.message="ARC observer only";}
  }
  else if(!strcmp(op,"arcStart")){
   char id[25]{},choice[12]{};
   if(!controller||!c.assist.arc.loaded||std::strcmp(controller,c.assist.arc.model.controller)||
     !string(r,"modelId",id,sizeof id)||!string(r,"mode",choice,sizeof choice)||
     !cJSON_IsTrue(get(r,"reviewed"))||!cJSON_IsTrue(get(r,"supervised"))||
     (std::strcmp(choice,"heat")&&std::strcmp(choice,"hybrid"))||c.owner!=Source::Local)
    error="Review model and supervise the selected ARC profile in Standalone";
   else error=c.assist.startArc(c,now,!std::strcmp(choice,"heat")?Arc::Heat:Arc::Hybrid,id);
  }
  else if(!strcmp(op,"profileStart"))error=c.assist.start(c,now);
  else if(!strcmp(op,"profileResume"))error=c.assist.start(c,now,true);
  else if(!strcmp(op,"profilePause"))error=c.assist.pause(c);
  else if(!strcmp(op,"calibrationStart")||!strcmp(op,"manualRefit")){
   CalibrationPlan p;ManualModel m;uint32_t run=0;
   const auto* model=get(r,"manualModel");bool retry=!strcmp(op,"manualRefit");
   if(!cJSON_IsTrue(get(r,"emptyDrumConfirmed"))||!cJSON_IsTrue(get(r,"supervised")))
    error="Confirm empty drum and supervision of the reviewed test";
   else if((retry||model)&&(!field(model,"gain",m.gain,0,30)||!field(model,"tau",m.tau,15,2400)||
            !field(model,"delay",m.delay,0,60)||!m.valid()))error="Invalid manual thermal model";
   else if(retry){
    if(!counter(r,"runId",run,1))error="Missing run ID";
    else error=c.assist.retryManual(c,now,run,m);
   }else if(!plan(get(r,"plan"),p)||(model&&!p.stune))error="Invalid calibration plan";
   else {error=c.assist.calibrate(c,p,now);if(error.empty())c.assist.manualModel=m;}
  }
  else if(!strcmp(op,"calibrationVerify")){
   uint32_t run=0;
   if(!counter(r,"runId",run,1)||!cJSON_IsTrue(get(r,"emptyDrumConfirmed"))||
      !cJSON_IsTrue(get(r,"supervised"))||!cJSON_IsTrue(get(r,"verificationReviewed")))
    error="Review the candidate, confirm the empty drum and supervise verification";
   else error=c.assist.verify(c,now,run);
  }
  else if(cancel){c.assist.clock(now);error=c.assist.cancelCalibration(c);}
  else if(!strcmp(op,"calibrationSave"))error=c.assist.saveCandidate(c);
  else if(!strcmp(op,"presetSave")){PidPreset p;if(!preset(get(r,"preset"),p))error="Invalid preset";else error=c.assist.savePreset(c,p);}
  else if(!strcmp(op,"presetApply")){uint32_t i;if(!counter(r,"index",i,0,7)||i>=c.assist.saved.presetCount)error="Preset no longer exists";else error=c.assist.applyPreset(c,c.assist.saved.presets[i]);}
  else if(!strcmp(op,"presetRollback"))error=c.assist.rollback(c);
  else if(!strcmp(op,"batch")){char beans[64]{},notes[128]{};float weight;if(c.running||c.assist.busy())error="Finish current operation before changing batch";else if(!string(r,"beans",beans,sizeof beans,true)||!string(r,"notes",notes,sizeof notes,true)||!field(r,"weight",weight,0,5000))error="Invalid batch details";else{c.beans=beans;c.notes=notes;c.weight=weight;if(c.assist.arc.loaded&&!c.assist.arc.model.matches(c))c.assist.arc.unload();}}
  else error="Unknown assist operation";
 }
 if(!readonly){if(error.empty()){++c.controlRevision;c.notice=c.assist.message;}if(local||operation[0]){c.assist.lastOperation=local?std::string("screen:")+op:operation;c.assist.lastOutcome=error.empty()?"applied":error;}}
 b(out,"ok",error.empty());if(!error.empty())s(out,"error",error.c_str());n(out,"epoch",c.controlEpoch);n(out,"revision",c.controlRevision);cJSON_AddItemToObject(out,"assist",status(c,now,true));return out;
}
}
}
