#include "../main/core.hpp"
#include <cassert>
#include <iostream>
#include <random>
using namespace cubean;
static void valid(Core &c,uint64_t now=1000){c.temp=25;c.lastRx=now;}
int main(){
 Core idle;assert(idle.canIdle());idle.heat=1;assert(!idle.canIdle());idle.heat=0;idle.running=true;assert(!idle.canIdle());idle.running=false;idle.fault=true;assert(!idle.canIdle());idle.fault=false;idle.owner=Source::Ble;assert(!idle.canIdle());idle.owner=Source::Local;idle.cooling=true;assert(!idle.canIdle());idle.cooling=false;idle.pid=true;assert(!idle.canIdle());idle.pid=false;idle.fan=1;assert(!idle.canIdle());idle.fan=0;idle.drum=2;assert(!idle.canIdle());
 Decoder atom;
 assert(std::isnan(atom.decode(0,-1,1000)));
 assert(std::isnan(atom.decode(4095,-1,1000)));
 float x=std::log(3500.f/595.f), expected=74.49f-24.65f*x-.24f*x*x*x;
 assert(std::fabs(atom.decode(3500,-1,1000)-expected)<.001f);
 assert(std::isnan(atom.decode(0,-1,1100)));
 assert(std::fabs(atom.decode(2000,0x30,1200)-(-66.198f*std::asin(.00063224f*2000-1.4507f)+162.93f))<.001f);
 Core diagnostic;uint8_t rawFrame[11]={0xfe,0xef,0,0};
 diagnostic.receive(rawFrame,1000);
 assert(diagnostic.validPackets==1&&diagnostic.rejectedTemps==1&&diagnostic.fault&&!diagnostic.fresh(1000));
 rawFrame[2]=3500>>8;rawFrame[3]=3500&255;diagnostic.receive(rawFrame,1300);
 assert(diagnostic.validPackets==2&&diagnostic.rawTemp==3500&&diagnostic.fresh(1300)&&diagnostic.fault);
 int frames=0;Core c;valid(c);
 auto packet=c.packet(1000);
 Parser p;
 // Every possible split boundary, several frames per input, and overlap resync.
 for(int split=0;split<=11;split++){
  Parser q;
  for(int i=0;i<split;i++)q.feed(packet[i],[&](const uint8_t*){frames++;});
  for(int i=split;i<11;i++)q.feed(packet[i],[&](const uint8_t*){frames++;});
 }
 assert(frames==12);
 for(int k=0;k<30;k++)for(auto b:packet)p.feed(b,[&](const uint8_t*){frames++;});
 assert(frames==42);
 p.feed(0xfe,[&](const uint8_t*){assert(false);});
 for(auto b:packet)p.feed(b,[&](const uint8_t*){frames++;});
 assert(frames==43);
 auto bad=packet;bad[10]^=1;for(auto b:bad)p.feed(b,[&](const uint8_t*){assert(false);});
 for(auto b:packet)p.feed(b,[&](const uint8_t*){frames++;});
 assert(frames==44);assert(p.badChecksums==1&&p.bytes>0);assert(p.lastBad==bad&&p.expectedSum==packet[10]);
 assert(p.recentCount==32);for(int i=0;i<11;i++)assert(p.recent[21+i]==packet[i]);
 std::mt19937 rng(18);for(int i=0;i<100000;i++)p.feed(rng()&255,[](const uint8_t*){});
 // OFF cannot restart manual or PID output.
 assert(c.command("OT1;75",Source::Local,1000).empty());assert(c.heat==75);
 c.select(Source::Local,1050);assert(c.heat==75);
 c.command("OFF",Source::Local,1100);c.tick(1200);assert(!c.heat&&!c.manual&&!c.pid);
 c.command("PID;ON",Source::Local,1300);c.tick(2400);assert(c.heat>0);
 c.command("OFF",Source::Local,2500);c.tick(2600);assert(!c.heat&&!c.pid);
 assert(!c.command("OT1;-1",Source::Local,2600).empty());assert(!c.heat);
 assert(!c.command("OT1;256",Source::Local,2600).empty());assert(!c.heat);
 assert(!c.command("PID;SV;",Source::Local,2600).empty());
 // Selection, wrong-owner rejection, universal stop, stale telemetry latch.
 c.select(Source::Ble,2700);assert(!c.command("OT1;90",Source::Serial,2800).empty());
 valid(c,2800);c.command("OT1;90",Source::Ble,2800);assert(c.heat==90);
 c.tick(5901);assert(!c.heat&&c.fault);
 valid(c,6000);assert(!c.command("OT1;90",Source::Ble,6000).empty());
 assert(!c.command("ACK",Source::Local,6100).empty());assert(c.fault);
 for(uint64_t t=6100;t<=9100;t+=1000){valid(c,t);c.tick(t);}
 assert(c.fault&&!c.heat&&c.faultRestartReady(9100));
 assert(!c.command("OT1;30",Source::Ble,9100).empty());
 assert(c.command("OT1;30",Source::Local,9100).empty());assert(!c.fault&&c.heat==30&&c.owner==Source::Local);
 c.command("OFF",Source::Serial,9200);assert(!c.heat);
 c.tick(22000);assert(c.owner==Source::Local&&!c.heat);
 // Response channel units are independent.
 valid(c,23000);c.command("UNITS;F",Source::Serial,23000);
 assert(c.command("READ",Source::Serial,23000).find("77.0")!=std::string::npos);
 assert(c.command("READ",Source::Ble,23000).find("25.0")!=std::string::npos);
 assert(c.command("READ",Source::Serial,30000).find("nan")!=std::string::npos);
 // RoR and events; local markers still operate in remote mode.
 c.select(Source::Ble,23000);c.command("MARK;CHARGE",Source::Local,23000);assert(c.running);
 for(int i=1;i<=31;i++){c.temp=25+i*.1f;c.lastRx=23000+i*1000;c.tick(c.lastRx);}
 assert(std::fabs(c.ror-6)<.01);
 assert(!c.mark(FCe,54000));assert(c.mark(Dry,55000));assert(c.mark(FCs,56000));
 assert(c.mark(Drop,57000));assert(!c.running&&c.cooling&&c.events[Drop]==34);
 assert(!c.mark(Drop,58000));
 assert(c.mark(Charge,59000));assert(c.count==0&&c.events[FCs]==-1);
 Lines l;int lines=0;std::string commands="OT1;50\r\nREAD\n";
 for(char ch:commands)l.feed((uint8_t*)&ch,1,[&](const std::string&){lines++;});
 assert(lines==2);
 std::string overflow(150,'x');overflow+="\nREAD\n";
 l.feed((const uint8_t*)overflow.data(),overflow.size(),[&](const std::string&s){assert(s=="READ");lines++;});assert(lines==3);
 uint8_t invalid[11]={0xfe,0xef,0,0};valid(c,59000);c.receive(invalid,59000);assert(c.fault&&!c.fresh(59000));
 assert(!c.command("ACK",Source::Local,59000).empty());
 c.stop();valid(c,60000);c.command("OT1;100",Source::Local,60000);
 packet=c.packet(60000);uint8_t sum=0;for(int i=0;i<10;i++)sum+=packet[i];assert(sum==packet[10]);
 std::cout<<"PASS: framing, resync, stop/PID, input validation, ownership, timeout, units, milestones, RoR, decoder, checksum\n";
}
