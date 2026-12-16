#include "../main/core.hpp"
#include <cassert>
#include <memory>
#include <iostream>
#include <fstream>
#include <sstream>
using namespace cubean;
using S=CalibrationState;
constexpr uint64_t epoch=517015;
static void reading(Core&c,uint64_t t,float y=25){
 c.temp=y;c.lastRx=t;c.tick(t);
}
static auto active(S phase){
 auto c=std::make_unique<Core>();
 c->setpoint=173;c->kp=11;c->ki=1.25;c->kd=3;c->temp=25;c->lastRx=epoch;
 auto &a=c->assist;
 assert(a.calibrate(*c,{},epoch).empty());
 a.calState=phase;
 if(phase==S::Step){c->heat=30;a.pulse.on=1;a.pulse.level=30;}
 if(phase==S::Review||phase==S::Verify||phase==S::Cooling){
  a.modelGain=8;a.modelTau=95;a.modelDelay=10;a.baselineTemp=25;a.candidateReady=true;
  a.candidate=a.beforeCal;a.candidate.kp=2;a.candidate.ki=.05;a.candidate.kd=0;a.candidate.control.kind=1;
  if(phase==S::Verify){
   a.calState=S::Review;assert(a.verify(*c,epoch,a.runId).empty());assert(c->kp==2&&c->pid);
  }
  if(phase==S::Cooling)a.stopHardware(*c,true);
 }
 return c;
}
static void rejected(Core&c,uint64_t t){
 auto&a=c.assist;
 assert(!a.calBusy()&&(a.calState==S::Cancelled||a.calState==S::Failed));
 assert(!a.candidate.verified&&!a.candidateReady&&!a.canSave()&&!a.saveCandidate(c).empty());
 assert(!c.heat&&!c.pid&&c.cooling&&c.fan==100&&c.drum==2);
 assert(c.kp==11&&c.ki==1.25&&c.kd==3&&c.setpoint==173&&c.control.kind==0);
 assert(a.calEnded==t&&a.elapsedMs(t+9000000)==t-epoch);
 assert(!a.temporaryGains&&!a.saved.hasActive&&a.saved.presetCount==0);
 auto reboot=std::make_unique<Core>();reboot->assist.saved=a.saved;
 reading(*reboot,10000);assert(!reboot->heat&&!reboot->pid&&!reboot->assist.busy()&&!reboot->assist.canSave());
}
static bool check(RoastAssist&a,const char*name){
 for(auto&why:a.failures)if(why.find(name)!=std::string::npos)return true;
 return false;
}
int main(int argc,char **argv){
 int combinations=0;
 for(S stage:{S::Baseline,S::Step,S::Observe,S::Fit,S::Review,S::Verify,S::Cooling}){
  for(int action=0;action<14;action++){
   auto cp=active(stage);auto&c=*cp;auto&a=c.assist;
   assert(!c.canIdle()&&!c.networkSetupAllowed(epoch)&&!c.beginUpdate(epoch)&&!c.mark(Charge,epoch));
   assert(!a.saveCandidate(c).empty());
   uint64_t t=epoch+1500;c.lastRx=t;
   switch(action){
    case 0:c.command("ESTOP",Source::Local,t);break;
    case 1:c.command("OT1;40",Source::Web,t);break;
    case 2:c.command("OT2;50",Source::Local,t);break;
    case 3:c.command("DRUM;0",Source::Local,t);break;
    case 4:c.lastRx=t-3001;c.tick(t);assert(check(a,"Telemetry"));break;
    case 5:c.fault=true;c.tick(t);assert(check(a,"fault"));break;
    case 6:c.maintenance=true;c.tick(t);assert(check(a,"Maintenance"));break;
    case 7:t=epoch+a.calPlan.maxSeconds*1000;reading(c,t);assert(check(a,"Total"));break;
    case 8:a.clock(t);assert(a.cancelCalibration(c).empty());break;
    case 9:c.command("OFF",Source::Local,t);break;
    case 10:c.panelPresent=true;c.panelSeen=t;c.tick(t);assert(check(a,"panel"));break;
    case 11:c.command("COOL;0",Source::Web,t);break;
    case 12:c.command("PREHEAT;CANCEL",Source::Local,t);break;
    case 13:reading(c,t,140);assert(check(a,"BT"));break;
   }
   rejected(c,t);++combinations;
  }
 }
 std::cout<<"PASS "<<combinations<<" interruption/limit cases across all 7 phases, restoration, frozen clock and cold restart\n";
 auto cp=active(S::Baseline);
 for(unsigned i=0;i<=300;i++)reading(*cp,epoch+i*1000,25+.08f*i);
 rejected(*cp,epoch+300000);assert(check(cp->assist,"Baseline drift")&&check(cp->assist,"SD")&&check(cp->assist,"trend"));
 cp=active(S::Baseline);
 for(unsigned i=0;i<=150;i+=2)reading(*cp,epoch+i*1000);
 assert(!cp->heat&&cp->assist.calState==S::Baseline);
 for(unsigned i=151;i<=211;++i)reading(*cp,epoch+i*1000);
 assert(cp->heat==30&&cp->assist.pulse.on==210000);
 reading(*cp,epoch+212000,135);
 assert(!cp->heat&&cp->fan==30&&cp->assist.calState==S::Observe);
 reading(*cp,epoch+213000,139);reading(*cp,epoch+214000,141);
 assert(cp->assist.offPeak==141&&check(cp->assist,"141."));rejected(*cp,epoch+214000);
 cp=active(S::Observe);cp->fan=100;reading(*cp,epoch+1000);
 assert(check(cp->assist,"Airflow"));rejected(*cp,epoch+1000);
 for(S s:{S::Fit,S::Review,S::Verify,S::Cooling}){
  cp=active(s);uint64_t t=epoch+cp->assist.phaseLimit()*1000;reading(*cp,t,70);rejected(*cp,t);assert(!cp->assist.failures.empty());
 }
 cp=active(S::Verify);reading(*cp,epoch+1000,100.1f);
 rejected(*cp,epoch+1000);assert(check(cp->assist,"Verification peak"));
 cp=active(S::Verify);
 for(int i=1;i<=31;i++)reading(*cp,epoch+1000*i,i==20?87:90);
 assert(cp->assist.calState==S::Verify);
 for(int i=32;i<=51;i++)reading(*cp,epoch+1000*i,90);
 assert(!cp->heat&&!cp->pid&&cp->assist.calState==S::Cooling&&!cp->assist.canSave());
 reading(*cp,epoch+52000,51);assert(!cp->assist.canSave());
 reading(*cp,epoch+53000,50);assert(cp->assist.canSave());
 auto &saved=cp->assist.saved;
 saved.active=PidPreset::capture(*cp);saved.hasActive=true;saved.active.verified=true;
 saved.active.testedLow=98;saved.active.testedHigh=102;saved.active.testedFan=35;saved.active.revision=4;
 assert(cp->assist.saveCandidate(*cp).empty());assert(!cp->assist.saveCandidate(*cp).empty());
 assert(cp->assist.rollback(*cp).empty()&&cp->kp==11&&!cp->heat);
 assert(saved.active.verified&&saved.active.revision==4&&saved.active.testedLow==98&&saved.active.testedHigh==102&&saved.active.testedFan==35);
 cp->kp=10;
 assert(cp->assist.rollback(*cp).empty()&&saved.previous.kp==10&&!saved.previous.verified);
 cp=active(S::Review);cp->assist.modelTau=2200;cp->assist.modelGain=3;
 assert(!cp->assist.canVerify(*cp,epoch));reading(*cp,epoch+1000);
 assert(check(cp->assist,"Minimum verification"));rejected(*cp,epoch+1000);
 std::cout<<"PASS drift, missing window, stable recovery, early cut, delayed peak, forced airflow, phase limits, infeasible verification, overshoot, continuous dwell, cooling, save and rollback\n";
 assert(argc==2);std::ifstream in(argv[1]);assert(in);
 Trace trace;float seconds,bt;int heat,fan,phase;
 while(in>>seconds>>bt>>heat>>fan>>phase){
  trace.push_back({uint32_t(std::round(seconds*1000)),bt,uint8_t(heat),uint8_t(fan),
     uint8_t(phase==3?S::Observe:S(phase)),2});
 }
 assert(trace.size()==673);
 ResponseFit fit;Problems why;
 // Give legacy data the most favorable interpretation: count its 16 analysis
 // samples as valid fixed-airflow, heat-off data. It still lacks observation.
 assert(!fit.prepare(trace,60,Pulse{60000,660000,30},27.7f,CalibrationPlan{},why));
 bool insufficient=false;
 for(auto &reason:why){std::cout<<reason<<"\n";insufficient|=reason.find("Heater-off ")==0;}
 assert(insufficient&&why.size()==2&&std::fabs(fit.offSpan-15)<.0005&&why.back().find("samples 16;")!=std::string::npos);std::cout<<"PASS run 3: old trace insufficient for dual-phase identification\n";
}
