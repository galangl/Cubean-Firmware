#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
static void reading(Core&c,uint64_t now,float temp=25){c.temp=temp;c.lastRx=now;c.tick(now);}
static std::string web(Core&c,const std::string&s,uint64_t now){return c.webCommand(s,c.controlEpoch,c.controlRevision,now);}
int main(){
 // Automatic control starts without a manual temperature confirmation.
 for(int kind=0;kind<3;kind++){Core c;reading(c,1000);c.control.kind=kind;c.control.b0=.03;assert(web(c,"PREHEAT;200",1000).empty());assert(c.pid&&c.preheating&&!c.running);}
 for(Source remote:{Source::Ble,Source::Serial,Source::ArtisanWS}){
  Core c;c.select(remote,1000);reading(c,1000);if(remote==Source::ArtisanWS)assert(c.claimNetwork(remote,7,1000));
  assert(c.command("OT1;50",remote,1000).empty());auto oldEpoch=c.controlEpoch,oldRev=c.controlRevision;
  c.tick(4001);assert(c.fault&&!c.heat&&!c.pid&&c.cooling);
  for(uint64_t t=5000;t<=8000;t+=1000){reading(c,t);assert(!c.command("OT1;50",remote,t).empty());assert(!c.command("PID;ON",remote,t).empty());assert(c.fault&&!c.heat&&!c.pid);}
  assert(c.faultRestartReady(8000)&&c.canUseWeb(8000));
  assert(!c.webCommand("OT1;50",oldEpoch,oldRev,8000).empty());assert(c.fault&&!c.heat);
  assert(!web(c,"OT1;not-a-number",8000).empty());assert(!web(c,"PREHEAT;999",8000).empty());assert(c.fault);
  assert(web(c,c.controlConfigLine(),8000).empty());assert(c.fault&&!c.heat); // Editing cannot acknowledge or resume heat.
  assert(web(c,"OT1;30",8000).empty());assert(!c.fault&&c.heat==30&&!c.pid&&!c.cooling&&c.owner==Source::Local);
 }
 // A single stale sample is not a recovery stream; discontinuities reset the wait.
 Core c;reading(c,1000);c.command("OT1;30",Source::Local,1000);c.tick(4001);
 reading(c,5000);c.tick(8000);assert(!c.faultRestartReady(8000));c.tick(8001);assert(c.faultHealthySince==0);
 reading(c,9000);reading(c,10000);c.panelPresent=true;c.panelSeen=10001;c.tick(10001);assert(!c.faultRestartReady(10001)&&c.faultHealthySince==0);c.panelPresent=false;
 for(uint64_t t=11000;t<=14000;t+=1000)reading(c,t);assert(c.faultRestartReady(14000)&&c.fault&&!c.heat);
 assert(c.command("OT1;20",Source::Local,14000).empty());assert(!c.fault&&c.heat==20);
 // Overtemperature requires cooling 5 C below the threshold and a healthy stream.
 Core hot;reading(hot,1000);assert(web(hot,"PREHEAT;200",1000).empty());reading(hot,2000,221);
 assert(hot.fault&&hot.faultRestartBelow==215&&!hot.pid&&!hot.heat&&hot.cooling);
 for(uint64_t t=3000;t<=6000;t+=1000)reading(hot,t,216);assert(!hot.faultRestartReady(6000));assert(!web(hot,"OT1;10",6000).empty());
 for(uint64_t t=7000;t<=10000;t+=1000)reading(hot,t,215);assert(hot.faultRestartReady(10000));
 // Invalid/blocked starts don't clear the fault; explicit cooling off can clear it without heating.
 assert(!web(hot,"PREHEAT;80",10000).empty());assert(hot.fault&&!hot.heat);
 assert(web(hot,"COOL;0",10000).empty());assert(!hot.fault&&!hot.heat&&!hot.pid&&!hot.cooling);
 assert(web(hot,"PREHEAT;200",10000).empty());assert(hot.preheating&&hot.pid);
 // STOP is also a non-heating way to dismiss a recovered fault; unresolved faults remain.
 Core stopped;reading(stopped,1000);stopped.command("OT1;30",Source::Local,1000);stopped.tick(4001);
 assert(web(stopped,"ESTOP",4001).empty()&&stopped.fault&&!stopped.heat);
 for(uint64_t t=5000;t<=8000;t+=1000)reading(stopped,t);
 assert(web(stopped,"ESTOP",8000).empty()&&!stopped.fault&&!stopped.heat&&stopped.cooling);
 // Automatic hold restart needs an explicit local/web action, not returning data.
 Core hold;reading(hold,1000);assert(web(hold,"PID;ON",1000).empty());hold.tick(4001);
 for(uint64_t t=5000;t<=8000;t+=1000)reading(hold,t);
 assert(hold.fault&&!hold.pid&&!hold.heat);assert(web(hold,"PID;ON",8000).empty());assert(!hold.fault&&hold.pid&&!hold.heat);
 Core reboot;assert(!reboot.heat&&!reboot.pid&&!reboot.preheating);
 std::cout<<"PASS: no BT confirmation, all three controllers; fault stops heat; 3-second continuous healthy recovery and overtemperature hysteresis; no data/reconnect/external-command auto-resume; stale/invalid edits rejected; explicit screen/web restart or non-heating STOP/cooling-off; no heating restored at boot\n";
}
