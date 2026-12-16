#include "../main/core.hpp"
#include <cassert>
#include <cstdio>
#include <deque>
#include <memory>
#include <iostream>
#include <algorithm>
using namespace cubean;
using S=CalibrationState;
static constexpr uint64_t start=87113;
static void sense(Core&c,uint64_t t,float y){c.temp=y;c.lastRx=t;}
static auto begin(CalibrationPlan p={}){
 auto c=std::make_unique<Core>();sense(*c,start,25);
 assert(c->assist.calibrate(*c,p,start).empty());
 return c;
}
static bool contains(const RoastAssist&a,const char*key){
 for(auto &item:a.failures)if(item.find(key)!=std::string::npos)return true;
 return false;
}
static void safe(Core&c){
 assert(c.heat==0&&!c.pid&&!c.assist.temporaryGains&&c.kp==12&&c.ki==1.5&&c.kd==5&&c.control.kind==0);
 assert(!c.assist.calBusy()&&!c.assist.verifiedCandidate&&!c.assist.candidateReady);
 assert(!c.assist.saveCandidate(c).empty()&&!c.assist.saved.hasActive);
 auto elapsed=c.assist.elapsedMs(start+8000000);
 assert(elapsed==c.assist.elapsedMs(start+18000000));
}
static void simulate(double k,double tau,int delay,double noise,int kind,bool pass,bool skipped=false,
                     bool asymmetric=false,bool drift=false,bool rejectVerify=false){
 CalibrationPlan plan;plan.kind=kind;
 if(tau<400){plan.heat=20;plan.stepSeconds=360;plan.tempLimit=180;plan.verifyTarget=120;}
 auto cp=begin(plan);auto&c=*cp;auto&a=c.assist;double y=25;
 std::deque<double> history(delay*100,0);
 bool reviewed=false,hold=false,cooling=false,missed=false;
 auto oldSetpoint=c.setpoint;
 for(uint64_t tick=0;tick<plan.maxSeconds*100&&a.calBusy();tick++){
  uint64_t t=start+tick*10;
  const double applied=history.empty()?c.heat:history.front();
  if(!history.empty()){history.pop_front();history.push_back(c.heat);}
  const double actualTau=(asymmetric&&applied==0)?tau*.2:tau;
  y+=(25+k*applied-y)*.01/actualTau;
  // Simulate missing telemetry buckets rather than interpolating BT.
  if(skipped&&(a.calState==S::Step||a.calState==S::Observe)&&tick%17300<110){missed=true;}
  else if(tick%31==0){
   const double warm=drift?std::max(0.,12.-tick*.001):0;
   sense(c,t,y+warm+noise*std::sin(tick*.013));
  }
  c.tick(t);
  assert(c.heat<=plan.heat);
  if(a.calState==S::Review){
   if(!reviewed){
    reviewed=true;assert(a.candidateReady&&!a.candidate.verified&&!c.heat&&!c.pid);
    assert(!a.saveCandidate(c).empty());
    assert(!a.verify(c,t,a.runId+1).empty());
    if(!rejectVerify){
     assert(std::fabs(a.modelTau-tau)<.04*tau&&std::fabs(a.modelGain-k)<.04*k);
     assert(std::fabs(a.modelDelay-delay)<=2);
     assert(a.fit.predictOn<1&&a.fit.predictOff<1);
     assert(a.fit.coverage>=1.5*a.modelTau&&a.fit.onR2>=.97&&a.fit.r2>=.97);
    }
   }
   assert(!c.pid&&c.heat==0);
   if(t-a.phaseStarted>=5000&&a.canVerify(c,t)){
    assert(a.verify(c,t,a.runId).empty());hold=true;
    assert(!a.verify(c,t,a.runId).empty());
   }
  }
  if(a.calState==S::Cooling){
   cooling=true;assert(!c.pid&&!c.heat&&c.kp==12&&!a.canSave());
   assert(c.fan==100&&c.cooling&&c.drum==2);
   // Forced cooling has a different airflow and cannot enter the model.
   y+=(25-y)*.01/120;
  }
 }
 std::cout<<"plant K="<<k<<" tau="<<tau<<" delay="<<delay<<" controller="<<kind
          <<" fitted K="<<a.modelGain<<" tau="<<a.modelTau<<" delay="<<a.modelDelay
          <<" R2="<<a.modelR2<<" held C="<<a.fit.predictOn<<"/"<<a.fit.predictOff
          <<" peak="<<a.offPeak<<" verify peak="<<a.verificationPeak<<" t="<<a.elapsedMs(a.calEnded)*.001
          <<" "<<calibrationStateName(a.calState);
 for(auto&s:a.failures)std::cout<<" | "<<s;
 std::cout<<std::endl;
 assert(!skipped||missed);
 if(drift)assert(a.pulse.on>140000&&a.pulse.on<300000);
 assert(c.setpoint==oldSetpoint);
 if(pass){
  assert(hold&&cooling&&a.calState==S::Complete&&a.verifiedCandidate&&a.canSave());
  assert(a.pulse.off-a.pulse.on<=plan.stepSeconds*1000&&a.offPeak>a.baselineTemp+a.fit.rise);
  assert(!c.pid&&!c.heat&&!c.cooling&&c.kp==12&&a.elapsedMs(a.calEnded+3600000)==a.calEnded-a.calStarted);
  assert(a.saveCandidate(c).empty()&&a.saved.hasPrevious&&!a.canSave());
  assert(!a.saveCandidate(c).empty()&&a.saved.presets[0].verified);
  assert(a.rollback(c).empty()&&c.kp==12&&!c.heat);
 }else{
  assert(a.calState==S::Failed&&!a.failures.empty());safe(c);
  if(!rejectVerify)assert(!hold);else assert(hold&&contains(a,"Verification 420"));
  if(asymmetric)assert(a.modelR2>.97&&contains(a,"Held-out heating RMSE"));
  if(tau==1600)assert(contains(a,"Elapsed coverage"));
  if(delay==72)assert(contains(a,"delay"));
  if(k==2)assert(contains(a,"End heat BT"));
  if(k==0)assert(contains(a,"Rise"));
 }
}
int main(){
 for(int kind=0;kind<3;kind++)simulate(8,95,10,.08,kind,true);
 for(int kind=0;kind<3;kind++)simulate(7.4,1000,18,.15,kind,true,true,false,true);
 simulate(7.6,1018,36,.10,1,true,true);
 simulate(7.4,1000,18,.15,1,false,false,true);
 simulate(6,65,18,.15,1,true);
 simulate(8,250,40,.2,1,false,false,false,false,true);
 simulate(2,95,10,.1,1,false);
 simulate(0,95,10,0,1,false);
 simulate(11,1600,18,.10,1,false);
 simulate(7,950,72,.10,1,false);
 std::cout<<"PASS: known plant estimates, predictions and verification / rejection"<<std::endl;
}
