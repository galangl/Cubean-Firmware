#include "../main/assist_protocol.hpp"
#include <cassert>
#include <memory>
#include <iostream>
using namespace cubean;
cJSON* op(Core&c,const char*name,uint32_t rev=0){auto*j=cJSON_CreateObject();wire::s(j,"op",name);wire::s(j,"operationId","one-operation");wire::n(j,"epoch",c.controlEpoch);wire::n(j,"revision",rev?rev:c.controlRevision);return j;}
bool apply(Core&c,cJSON*r){auto*j=wire::request(c,r,1000);bool ok=cJSON_IsTrue(wire::get(j,"ok"));cJSON_Delete(r);cJSON_Delete(j);return ok;}
int main(){auto c=std::make_unique<Core>();c->temp=25;c->lastRx=1000;
 RoastProfile p;strcpy(p.id,"p");strcpy(p.name,"Profile");p.count=2;p.points[0]={0,100,20,30};p.points[1]={600,200,40,30};auto*r=op(*c,"profileStage");cJSON_AddItemToObject(r,"profile",wire::profile(p));auto rev=c->controlRevision;assert(apply(*c,r));assert(c->heat==0);
 assert(!apply(*c,op(*c,"profileStart",rev)));assert(!apply(*c,op(*c,"profileStart")));c->mark(Charge,1000);assert(apply(*c,op(*c,"profileStart")));assert(!apply(*c,op(*c,"profileStart")));auto before=c->heat;
 r=op(*c,"get");assert(apply(*c,r)&&c->heat==before);assert(apply(*c,op(*c,"profilePause")));assert(!apply(*c,op(*c,"presetRollback")));assert(apply(*c,op(*c,"profileResume")));c->stop(true);assert(!apply(*c,op(*c,"profileResume")));
 c=std::make_unique<Core>();c->temp=25;c->lastRx=1000;r=op(*c,"calibrationStart");cJSON_AddItemToObject(r,"plan",wire::plan(CalibrationPlan{}));assert(!apply(*c,r));r=op(*c,"calibrationStart");cJSON_AddItemToObject(r,"plan",wire::plan(CalibrationPlan{}));wire::b(r,"emptyDrumConfirmed",true);wire::b(r,"supervised",true);assert(apply(*c,r));assert(apply(*c,op(*c,"calibrationCancel",1))&&c->heat==0);
 auto invalid=wire::profile(p);cJSON_ReplaceItemInObject(invalid,"heatLimit",cJSON_CreateString("70"));RoastProfile q;assert(!wire::profile(invalid,q));cJSON_Delete(invalid);
 // The wire plan must encode the entire timing contract. Reject legacy
 // automatic-start requests and fractional or underbudget plans.
 CalibrationPlan plan,bp;assert(plan.minimum()==4110&&plan.valid());
 auto *pj=wire::plan(plan);assert(wire::plan(pj,bp));
 assert(!bp.stune && bp.verifyLimit()==100);
 cJSON_DeleteItemFromObject(pj,"stune");
 bp.stune=true;assert(wire::plan(pj,bp) && !bp.stune); // old client
 auto *opt=cJSON_Duplicate(pj,true);wire::b(opt,"stune",true);
 assert(wire::plan(opt,bp)&&bp.stune&&bp.kind==1&&bp.verifyLimit()==92);
 auto *extended=cJSON_Duplicate(opt,true);
 cJSON_ReplaceItemInObject(extended,"maxSeconds",cJSON_CreateNumber(4800));
 for(double seconds:{299.,300.,300.5,301.,899.,899.5,900.,901.}){
  cJSON_ReplaceItemInObject(extended,"reviewSeconds",cJSON_CreateNumber(seconds));
  bool ok=wire::plan(extended,bp);
  assert(ok==(seconds==300||seconds==900));
  if(ok)assert(bp.review==seconds);
 }
 cJSON_ReplaceItemInObject(extended,"reviewSeconds",cJSON_CreateNumber(900));
 cJSON_ReplaceItemInObject(extended,"maxSeconds",cJSON_CreateNumber(4710));
 assert(wire::plan(extended,bp)&&bp.review==900);
 cJSON_ReplaceItemInObject(extended,"stune",cJSON_CreateFalse());assert(!wire::plan(extended,bp));
 cJSON_ReplaceItemInObject(extended,"stune",cJSON_CreateTrue());
 cJSON_ReplaceItemInObject(extended,"maxSeconds",cJSON_CreateNumber(4709));assert(!wire::plan(extended,bp));
 cJSON_Delete(extended);
 assert(wire::plan(opt,bp)&&bp.review==300&&bp.maxSeconds==4200);
 for(double power : {5.,30.,40.,41.,79.,80.,80.5,81.,100.}){
  cJSON_ReplaceItemInObject(opt,"heat",cJSON_CreateNumber(power));
  assert(wire::plan(opt,bp)==(power<=80));
  auto *legacy=cJSON_Duplicate(opt,true);cJSON_DeleteItemFromObject(legacy,"stune");
  assert(wire::plan(legacy,bp)==(power<=40));cJSON_Delete(legacy);
 }
 cJSON_ReplaceItemInObject(opt,"heat",cJSON_CreateNumber(80));
 cJSON_ReplaceItemInObject(opt,"kind",cJSON_CreateNumber(2));assert(!wire::plan(opt,bp));
 cJSON_ReplaceItemInObject(opt,"kind",cJSON_CreateNumber(1));
 cJSON_ReplaceItemInObject(opt,"stune",cJSON_CreateNumber(1));assert(!wire::plan(opt,bp));
 cJSON_Delete(opt);
 auto test=std::make_unique<Core>();test->temp=25;test->lastRx=1000;
 CalibrationPlan stune;stune.selectMethod(true,1);
 auto start=[&](bool consent){
  auto*req=op(*test,"calibrationStart");cJSON_AddItemToObject(req,"plan",wire::plan(stune));
  wire::b(req,"emptyDrumConfirmed",true);wire::b(req,"supervised",consent);return req;
 };
 stune.heat=80;test->pidMax=79;
 assert(!apply(*test,start(true))&&test->canIdle()&&!test->heat);
 test->pidMax=80;
 assert(!apply(*test,start(false))&&!test->heat&&!test->assist.busy());
 assert(apply(*test,start(true))&&test->assist.calPlan.stune&&!test->heat);
 for(bool detailed:{false,true}){
  auto *out=wire::status(*test,1000,detailed);
  auto *planInfo=wire::get(out,"calibrationPlan"),*id=wire::get(out,"identification");
  assert(wire::get(planInfo,"reviewSeconds")->valueint==900&&!wire::get(id,"reviewExpired"));
  assert(cJSON_IsTrue(wire::get(planInfo,"stune"))&&wire::get(planInfo,"heat")->valueint==80);
  assert(wire::get(id,"pulsePercent")->valueint==0&&cJSON_IsNull(wire::get(id,"signedBaselineCMin")));
  assert(std::fabs(wire::get(id,"baselineLimitCMin")->valuedouble-.15)<1e-6);
  assert(!wire::get(id,"heldOffRmse")&&!wire::get(id,"heldOffBiasC"));
  cJSON_Delete(out);
 }
 auto *detail=wire::status(*test,1000,true);
 assert(cJSON_IsTrue(wire::get(wire::get(detail,"calibrationPlan"),"stune")));
 assert(test->assist.calPlan.heat==80&&test->pidMax==80);
 assert(wire::get(wire::get(detail,"calibrationPlan"),"heat")->valueint==80);
 assert(!wire::get(wire::get(detail,"identification"),"onsetDelaySeconds"));
 assert(!wire::get(detail,"stune")&&!wire::get(detail,"candidate"));cJSON_Delete(detail);
 test->assist.fitEvaluated=true;test->assist.fit.onsetDelay=6;
 test->assist.signedBaselineCMin=-.0625f;test->assist.pulse.level=80;
 test->assist.fit.predictOff=6.75f;test->assist.fit.offBias=-5.25f;test->assist.fit.rise=75;
 for(bool detailed:{false,true}){
  auto *out=wire::status(*test,1000,detailed),*id=wire::get(out,"identification");
  assert(wire::get(id,"pulsePercent")->valueint==80);
  assert(wire::get(id,"signedBaselineCMin")->valuedouble==-.0625);
  assert(wire::get(id,"heldOffRmse")->valuedouble==6.75&&wire::get(id,"heldOffBiasC")->valuedouble==-5.25);
  assert(std::fabs(wire::get(id,"rmseLimit")->valuedouble-4.5)<1e-6);
  if(!detailed)assert(!wire::get(out,"candidate")&&!wire::get(out,"presets"));
  cJSON_Delete(out);
 }
 test->assist.stune.ready=true;test->assist.stune.kp=.75f;
 test->assist.stunePreview.peak=91;
 detail=wire::status(*test,1000,true);
 auto *numbers=wire::get(detail,"stune");
 assert(wire::get(wire::get(detail,"identification"),"onsetDelaySeconds")->valuedouble==6);
 assert(wire::get(numbers,"kp")->valuedouble==.75&&wire::get(numbers,"predictedPeak")->valuedouble==91);
 assert(!wire::get(detail,"candidate"));cJSON_Delete(detail);
 auto &expired=test->assist;
 expired.calState=CalibrationState::Review;expired.candidateReady=expired.modelSupported=true;
 expired.modelGain=7;expired.modelTau=950;expired.modelDelay=7;expired.baselineTemp=25;
 test->lastRx=901000;test->tick(901000);
 assert(expired.reviewExpired&&!test->heat&&!test->pid);
 for(bool detailed:{false,true}){
  auto *out=wire::status(*test,901000,detailed);
  assert(cJSON_IsTrue(wire::get(wire::get(out,"identification"),"reviewExpired")));
  assert(cJSON_IsFalse(wire::get(out,"canVerify"))&&cJSON_IsFalse(wire::get(out,"canSaveCalibration")));
  assert(!wire::get(out,"candidate")&&wire::get(out,"phaseRemaining")->valueint==0);
  cJSON_Delete(out);
 }
 for(auto field:{"settleSeconds","observeSeconds","computeSeconds","reviewSeconds","verifySeconds","coolSeconds"}){
  auto*copy=cJSON_Duplicate(pj,true);cJSON_DeleteItemFromObject(copy,field);assert(!wire::plan(copy,bp));cJSON_Delete(copy);
 }
 for(auto field:{"baselineSeconds","stepSeconds","heat","fan","tempLimit","verifyTarget","band","dwellSeconds","maxSeconds","kind"}){
  auto*copy=cJSON_Duplicate(pj,true);cJSON_ReplaceItemInObject(copy,field,cJSON_CreateNumber(wire::get(pj,field)->valuedouble+.5));
  assert(!wire::plan(copy,bp));cJSON_Delete(copy);
 }
 cJSON_ReplaceItemInObject(pj,"maxSeconds",cJSON_CreateNumber(plan.minimum()-1));assert(!wire::plan(pj,bp));
 cJSON_ReplaceItemInObject(pj,"maxSeconds",cJSON_CreateNumber(plan.minimum()));assert(wire::plan(pj,bp));
 cJSON_ReplaceItemInObject(pj,"maxSeconds",cJSON_CreateNumber(4801));assert(!wire::plan(pj,bp));cJSON_Delete(pj);
 c=std::make_unique<Core>();c->temp=25;c->lastRx=1000;
 auto &a=c->assist;
 assert(a.calibrate(*c,plan,1000).empty());
 a.modelGain=7.45f;a.modelTau=1000;a.modelDelay=13;a.baselineTemp=25;a.fitEvaluated=true;
 a.failures={"Tau sensitivity 26%; limit 20%","R2 0.89; minimum 0.97"};
 a.clock(130029);a.failCalibration(*c,"unsupported");
 auto *st=wire::status(*c,99999999,true);
 assert(wire::get(wire::get(st,"model"),"gain")->valuedouble>7&&!wire::get(st,"candidate"));
 assert(cJSON_GetArraySize(wire::get(st,"failedChecks"))==2&&!cJSON_IsTrue(wire::get(st,"canSaveCalibration")));
 assert(std::fabs(wire::get(st,"calibrationSeconds")->valuedouble-129.029)<1e-6);
 assert(!apply(*c,op(*c,"calibrationSave")));cJSON_Delete(st);
 // Largest possible trace: pin all pages to a single run and check actual
 // fractional timestamps and the first/last rows of each page.
 for(size_t i=0;i<plan.capacity;i++)a.calSamples.push_back({uint32_t(1000*i+(i==4800?0:123)),float(i),0,30,10,2});
 unsigned offset=0,pages=0;
 for(;;){
  r=op(*c,"calibrationData");wire::n(r,"runId",a.runId);wire::n(r,"offset",offset);
  auto*out=wire::request(*c,r,20000000);auto *rows=wire::get(out,"samples");
  assert(cJSON_IsTrue(wire::get(out,"ok"))&&wire::get(out,"offset")->valuedouble==offset);
  int count=cJSON_GetArraySize(rows);assert(count>0&&count<=180);++pages;
  for(int i=0;i<count;i++){
   auto *v=cJSON_GetArrayItem(rows,i);assert(cJSON_GetArraySize(v)==6);
   assert(std::fabs(cJSON_GetArrayItem(v,0)->valuedouble-a.calSamples[offset].ms*.001)<1e-6);
   assert(cJSON_GetArrayItem(v,1)->valuedouble==offset&&cJSON_GetArrayItem(v,5)->valueint==2);++offset;
  }
  bool more=cJSON_IsTrue(wire::get(out,"more"));cJSON_Delete(r);cJSON_Delete(out);
  if(!more)break;
 }
 assert(pages==27&&offset==4801);
 r=op(*c,"calibrationData");wire::n(r,"offset",4802);assert(!apply(*c,r));
 r=op(*c,"calibrationData");wire::n(r,"runId",a.runId+1);assert(!apply(*c,r));
 c->stop();assert(a.calibrate(*c,plan,1000).empty());
 a.calState=CalibrationState::Review;a.modelGain=7;a.modelTau=1000;a.modelDelay=10;a.baselineTemp=25;
 a.candidateReady=true;a.candidate=a.beforeCal;a.candidate.control.kind=1;a.candidate.kp=1;
 auto review=[&](unsigned run,bool confirm){
  auto *req=op(*c,"calibrationVerify");wire::n(req,"runId",run);
  wire::b(req,"emptyDrumConfirmed",true);wire::b(req,"supervised",true);
  wire::b(req,"verificationReviewed",confirm);return req;
 };
 c->temp=60;assert(!apply(*c,review(a.runId,false))&&!apply(*c,review(a.runId-1,true)));
 assert(!apply(*c,op(*c,"calibrationSave"))&&!c->pid&&!c->heat);
 assert(apply(*c,review(a.runId,true))&&c->pid&&a.temporaryGains);
 assert(!apply(*c,review(a.runId,true))&&!apply(*c,op(*c,"calibrationSave")));
 assert(apply(*c,op(*c,"calibrationCancel"))&&c->kp==12&&!c->heat);
 std::cout<<"PASS reviewed timing and verification, failed fit diagnostics, no implicit candidate, freeze, 4801 timestamped samples in 27 pages\n";
 std::cout<<"PASS structured protocol: strict inputs, explicit confirmation, stale/duplicate starts, emergency cancellation, read-only requests\n";
}
