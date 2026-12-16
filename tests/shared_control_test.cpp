#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
constexpr uint64_t now=600000;
void seed(Core &c,Source source=Source::Local){
 c.select(source,now);c.temp=184.5f;c.lastRx=now;
 c.heat=c.manual=55;c.fan=70;c.drum=2;c.armed=true;c.running=true;c.started=now-300000;c.session=8;c.count=2;
 c.samples[0]={0,190,0,70,65};c.samples[1]={300,184.5f,7.5f,55,70};c.lastSample=now;
 c.events[Charge]=0;c.events[Dry]=240;c.eventTemps[Dry]=152;c.beans="Retain roast";c.notes="Keep record";c.weight=350;
 if(source==Source::ArtisanWS)assert(c.claimNetwork(source,7,now));
}
void record(const Core &c){assert(c.running&&c.started==now-300000&&c.session==8&&c.count==2&&c.events[Dry]==240&&c.eventTemps[Dry]==152&&c.samples[1].temp==184.5f&&c.beans=="Retain roast"&&c.notes=="Keep record"&&c.weight==350);}
std::string web(Core &c,const char *cmd){return c.webCommand(cmd,c.controlEpoch,c.controlRevision,now);}
int main(){
 // Either UI can start from any mode without a separate ownership request.
 for(auto source:{Source::Local,Source::Web,Source::Ble,Source::Serial,Source::ArtisanWS})for(bool screen:{false,true}){
  Core c;seed(c,source);const auto oldEpoch=c.controlEpoch;
  assert((screen?c.command("OT1;60",Source::Local,now):web(c,"OT1;60")).empty());
  const Source shared=source==Source::Ble?Source::Ble:Source::Local;
  assert(c.owner==shared&&!c.networkActive&&c.heat==60&&c.fan==70&&c.drum==2);record(c);
  assert(web(c,"OT2;75").empty());assert(c.command("OT1;65",Source::Local,now).empty());assert(web(c,"OT2;80").empty());
  assert(c.heat==65&&c.fan==80&&c.owner==shared);record(c);
  c.disconnectNetwork(Source::ArtisanWS,7,oldEpoch);c.disconnectNetwork(Source::Web,8,oldEpoch);c.disconnectNetwork(Source::Web,9,c.controlEpoch);
  assert(c.heat==65&&!c.cooling);record(c);
  c.lastRx=now+20000;c.tick(now+20000);assert(c.heat==65&&!c.cooling&&c.running); // live sensor, no browser heartbeats
 }
 // Compare-and-apply is atomic at runtime: stale sliders cannot undo a screen stop or change.
 Core race;seed(race);auto epoch=race.controlEpoch,revision=race.controlRevision;
 assert(race.command("OT1;60",Source::Local,now).empty());assert(!race.webCommand("OT1;90",epoch,revision,now).empty());assert(race.heat==60);
 revision=race.controlRevision;assert(web(race,"OT2;75").empty());assert(!race.webCommand("OT1;90",epoch,revision,now).empty());assert(race.heat==60&&race.fan==75);
 epoch=race.controlEpoch;revision=race.controlRevision;assert(race.command("ESTOP",Source::Local,now).empty());assert(!race.webCommand("OT1;90",epoch,revision,now).empty());assert(!race.heat&&race.cooling);
 assert(race.webCommand("ESTOP",0,0,now).empty()); // Emergency cooling never waits for synchronized counters.
 assert(web(race,"OT1;30").empty());assert(race.heat==30&&!race.cooling);record(race);
 // Smooth Standalone selection preserves every output byte and PID state.
 Core pid;seed(pid,Source::ArtisanWS);pid.pid=true;pid.integral=12;pid.prevInput=184;pid.lastPid=now;auto packet=pid.packet(now);
 pid.select(Source::Local,now);assert(pid.packet(now)==packet&&pid.pid&&pid.integral==12&&pid.prevInput==184);record(pid);
 assert(web(pid,"OT2;80").empty());assert(pid.pid&&pid.heat==55);assert(web(pid,"OT1;60").empty());assert(!pid.pid&&pid.heat==60);
 // Validation happens before changing control mode; unrelated/read-only commands never take control.
 for(const char *cmd:{"OT1;101","OT2;-1","FILTER;0","DRUM;no","PID;SV;999","UNKNOWN;1"}){
  Core c;seed(c,Source::ArtisanWS);auto revision=c.controlRevision;assert(!web(c,cmd).empty());assert(c.owner==Source::ArtisanWS&&c.networkActive&&c.heat==55&&c.controlRevision==revision);
 }
 for(int block=0;block<4;block++){
  Core c;seed(c,Source::ArtisanWS);if(block==0)c.lastRx=now-3001;if(block==1)c.fault=true;if(block==2){c.panelPresent=true;c.panelSeen=now;}if(block==3)c.maintenance=true;
  assert(!web(c,"OT1;60").empty());assert(!c.command("OT1;60",Source::Local,now).empty());assert(c.owner==Source::ArtisanWS&&c.heat==55);
  assert(c.webCommand("ESTOP",0,0,now).empty());assert(c.owner==Source::Local&&!c.heat&&c.cooling);
 }
 Core marks;seed(marks,Source::ArtisanWS);assert(web(marks,"MARK;FC START").empty());assert(marks.owner==Source::ArtisanWS);assert(marks.command("MARK;DROP",Source::Local,now).empty());assert(marks.owner==Source::Local&&!marks.running&&!marks.heat&&marks.cooling);
 // Fresh sensor failure still stops heat even with no web connection involved.
 Core fault;seed(fault);fault.tick(now+3001);assert(fault.fault&&!fault.heat&&fault.cooling);
 std::cout<<"PASS: simultaneous screen/web adjustments, implicit manual control from all modes, roast/output/PID continuity, browser close and heartbeat independence, stale web edit rejection after screen/second browser/STOP, emergency bypass, validation and sensor-fault guards\n";
}
