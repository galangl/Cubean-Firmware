#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
static void valid(Core&c,uint64_t now){c.temp=25;c.lastRx=now;}
static std::string web(Core&c,const std::string&command,uint64_t now){return c.webCommand(command,c.controlEpoch,c.controlRevision,now);}
int main(){
 Core c;valid(c,1000);assert(c.preheatTarget==200&&!c.pid&&!c.preheating);
 assert(web(c,"PREHEAT;200",1000).empty());assert(c.pid&&c.preheating&&!c.running&&c.count==0&&c.fan==30&&c.drum==2&&c.setpoint==200);
 assert(!web(c,"OT2;20",1000).empty());assert(c.fan==30&&c.pid&&c.preheating);
 c.lastRx=2000;c.tick(2000);assert(c.heat<=10&&c.heat>0); // Existing slew limit, no immediate heater jump.
 c.temp=200;for(uint64_t t=3000;t<=18000;t+=1000){c.lastRx=t;c.tick(t);}assert(c.preheatReady&&!c.running&&c.count==0);
 auto heat=c.heat,fan=c.fan;assert(web(c,"MARK;Charge",18000).empty());assert(c.running&&!c.pid&&!c.preheating&&c.heat==heat&&c.manual==heat&&c.fan==fan&&c.count==0);
 assert(!web(c,"PREHEAT;200",18000).empty());assert(c.running&&c.heat==heat);c.lastRx=19000;c.tick(19000);assert(c.heat==heat&&c.count==1);
 Core preserve;valid(preserve,1000);preserve.count=1;preserve.samples[0]={600,205,3,30,70};preserve.events[Drop]=600;preserve.session=9;preserve.fan=70;
 assert(preserve.command("PREHEAT;195",Source::Local,1000).empty());assert(preserve.count==1&&preserve.session==9&&preserve.events[Drop]==600&&preserve.fan==70);
 auto rev=preserve.controlRevision;assert(preserve.command("OT1;45",Source::Local,1000).empty());assert(!preserve.pid&&!preserve.preheating&&preserve.heat==45);
 assert(!preserve.webCommand("PREHEAT;200",preserve.controlEpoch,rev,1000).empty());assert(preserve.heat==45);
 for(int block=1;block<5;block++){
  Core x;valid(x,1000);if(block==1)x.fault=true;if(block==2)x.lastRx=0;if(block==3){x.panelPresent=true;x.panelSeen=5000;}if(block==4)x.maintenance=true;
  if(block!=2)x.lastRx=5000;assert(!web(x,"PREHEAT;200",5000).empty());assert(!x.pid&&!x.heat&&!x.preheating);
 }
 for(auto value:{"","nan","inf","1e30","79","221","200;1"}){Core x;valid(x,1000);assert(!web(x,std::string("PREHEAT;")+value,1000).empty());assert(!x.pid&&!x.preheating);}
 for(auto command:{"ESTOP","OFF","COOL;100","PREHEAT;CANCEL","PID;OFF","OT2;0","DRUM;0"}){Core x;valid(x,1000);assert(web(x,"PREHEAT;200",1000).empty());x.heat=50;assert(web(x,command,1000).empty());assert(!x.heat&&!x.pid&&!x.preheating);}
 Core lost;valid(lost,1000);assert(web(lost,"PREHEAT;200",1000).empty());lost.heat=30;lost.tick(5001);assert(lost.fault&&!lost.heat&&lost.cooling&&!lost.preheating);
 Core hot;valid(hot,1000);assert(web(hot,"PREHEAT;200",1000).empty());hot.temp=221;hot.lastRx=2000;hot.tick(2000);assert(hot.fault&&!hot.heat&&hot.cooling);
 Core timeout;valid(timeout,1000);assert(web(timeout,"PREHEAT;200",1000).empty());timeout.lastRx=1801001;timeout.tick(1801001);assert(!timeout.preheating&&!timeout.pid&&!timeout.heat&&timeout.cooling);
 Core config;valid(config,1000);assert(web(config,config.controlConfigLine(),1000).empty());auto before=config.controlConfigLine();
 for(auto value:{"-1","3","nan","1e30","0.1"}){auto line=before;line.replace(15,1,value);assert(!web(config,line,1000).empty());assert(config.controlConfigLine()==before);}
 config.control.kind=2;assert(!web(config,"PREHEAT;200",1000).empty());config.control.b0=.03;assert(web(config,"PREHEAT;200",1000).empty());assert(!web(config,before,1000).empty());
 // All controllers run against a repeatable first-order thermal simulation.
 for(int mode=0;mode<3;mode++){
  Core sim;valid(sim,1000);sim.control.kind=mode;sim.control.b0=.03;sim.kp=2;sim.ki=.01;sim.kd=0;
  assert(web(sim,"PREHEAT;200",1000).empty());double y=25,highest=25;
  for(int n=1;n<=1200;n++){
   y+=(25+3*sim.heat-y)/100.;sim.temp=y;sim.lastRx=1000+n*1000;sim.tick(sim.lastRx);highest=std::max(highest,y);
   assert(!sim.fault&&sim.heat<=sim.pidMax&&std::isfinite(y));
  }
  assert(std::fabs(y-200)<3&&sim.preheatReady);std::cout<<controllerName(ControllerKind(mode))<<": simulated final "<<y<<" C, peak "<<highest<<" C\n";
  Core copy=sim;copy.temp=190;copy.lastRx+=1000;copy.tick(copy.lastRx);assert(sim.temp!=copy.temp); // No shared PID pointers after copy.
 }
 std::cout<<"PASS: preheat defaults/custom target, bounded heater start, readiness dwell, Charge retains heat and returns manual, no roast-data reset, shared-control conflicts, controller/parameter guards, stop/fan/drum/telemetry/time/temperature cancellation, all three thermal simulations and independent PID instances\n";
}
