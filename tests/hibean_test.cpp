#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
static constexpr Source B=Source::Ble,L=Source::Local;
static void tick(Core &c,uint64_t t){c.temp=145;c.lastRx=t;c.tick(t);}
static auto web(Core& c,const char*line,uint64_t t){return c.webCommand(line,c.controlEpoch,c.controlRevision,t);}
int main(){
 Core c;tick(c,1000);
 assert(!c.command("OT1;55",B,1000).empty());
 assert(c.command("OT1;50",L,1001).empty());assert(c.mark(Charge,1002));
 auto first=c.packet(1003);
 c.select(B,1004);assert(c.packet(1004)==first&&c.running);
 tick(c,21000);assert(c.owner==B&&!c.cooling&&c.heat==50);
 assert(c.command("OT2;35",B,21001).empty());
 assert(c.command("READ",B,21002)=="0,145.0,145.0,50,35\r\n");
 assert(!c.bleHeating);c.bleLost(false);assert(c.heat==50&&!c.cooling&&c.owner==B);
 assert(c.command("OT1;65",B,21003).empty()&&c.bleHeating);
 assert(c.command("OT2;40",L,21004).empty()&&c.owner==B&&c.bleHeating);
 assert(web(c,"OT2;45",21005).empty());
 assert(c.tc4Status(B,21005)=="0,145.0,145.0,65,45\r\n");
 auto rev=c.controlRevision;
 assert(c.command("OT1;55",B,21006).empty());
 // A timer sample a millisecond older than the latest control must not wrap.
 c.tick(21005);assert(c.heat==55&&c.bleHeating&&!c.cooling);
 assert(!c.webCommand("OT1;90",c.controlEpoch,rev,21007).empty());
 for(int i=1;i<40;i++){
  auto now=21006+i*1000;tick(c,now);assert(c.command("READ",B,now).size());
  assert(!c.cooling&&c.heat==55&&c.running);
 }
 assert(web(c,"OT1;45",60007).empty()&&!c.bleHeating&&c.owner==B);
 c.bleLost(false);tick(c,80000);assert(!c.cooling&&c.heat==45);
 assert(c.command("OT1;70",B,80001).empty()&&c.bleHeating);
 assert(c.command("OT2;60",L,80002).empty());
 assert(!c.command("OT1;bogus",B,94000).empty());
 tick(c,95001);assert(c.heat==70&&c.bleHeating);
 tick(c,95002);assert(c.owner==L&&c.cooling&&!c.heat&&c.running&&!c.bleHeating);
 assert(!c.command("OT1;50",B,95003).empty());
 c.select(B,95004);assert(c.cooling&&!c.heat);assert(!c.command("OT1;60",B,95004).empty());
 assert(c.command("COOL;0",L,95005).empty());assert(c.command("OT1;55",B,95006).empty());
 c.bleLost(false);assert(c.cooling&&!c.heat&&c.owner==L&&c.running);
 assert(c.command("ESTOP",L,95007).empty());rev=c.controlRevision;
 assert(!c.command("NEWROAST",B,95007).empty()&&c.running);
 assert(!c.webCommand("NEWROAST",c.controlEpoch,rev-1,95007).empty()&&c.running);
 auto batch=c.session;assert(web(c,"NEWROAST",95008).empty());
 assert(!c.running&&c.cooling&&!c.count&&c.elapsed(95009)==0&&!c.heat&&c.events[Drop]<0);
 assert(!web(c,"PREHEAT;200;80;3",95009).empty());
 assert(web(c,"COOL;0",95010).empty());assert(web(c,"PREHEAT;200;80;3",95011).empty());
 c.select(B,95012);
 tick(c,96011);assert(c.preheating&&c.pid&&c.heat==10&&!c.bleHeating);
 assert(c.command("COOL;0",B,96011).empty()&&c.fan>=30);
 assert(c.command("OT2;40",B,96011).empty()&&c.preheating);
 assert(c.command("MARK;CHARGE",L,96012).empty()&&c.heat==10&&c.session==batch+1&&!c.pid);
 assert(c.command("OT1;65",B,96013).empty());assert(c.mark(Drop,97011)&&c.cooling&&!c.heat);
 assert(c.command("NEWROAST",L,97012).empty()&&c.events[Charge]<0&&c.cooling&&c.owner==B);
 assert(c.command("COOL;0",L,97013).empty()&&web(c,"PREHEAT;200;80;3",97014).empty());
 c.raiseFault("Test");assert(web(c,"NEWROAST",97015).empty()&&c.fault&&!c.heat&&c.cooling);
 assert(!c.command("COOL;0",L,97016).empty()&&c.cooling);
 std::cout<<"PASS: HiBean + local + web, independent supervision, timeout boundaries, partial and completed batch restart, cooling and fault guards\n";
}
