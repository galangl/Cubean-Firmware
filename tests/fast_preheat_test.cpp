#include "../main/core.hpp"
#include <cassert>
#include <deque>
#include <iostream>
using namespace cubean;
static void at(Core &c,uint64_t ms,float t){c.temp=t;c.lastRx=ms;c.tick(ms);}
static void start(Core &c,float t=25,int ceiling=80){
 c.pidMax=ceiling;at(c,1000,t);
 assert(c.command("PREHEAT;200;80;3",Source::Local,1000).empty());
 assert(c.warmup.fast&&c.warmup.minutes==3&&c.pid&&c.preheating&&!c.heat);
}
static void model(int kind,double gain,int delay){
 Core c;c.control.kind=kind;start(c);
 std::deque<int> q(delay,0);double y=25,peak=25,worstHold=0;int ready=0,ramp=0;
 for(int i=1;i<900;i++){
  q.push_back(c.heat);
  y+=(25+gain*q.front()-y)/100;q.pop_front();
  peak=std::max(peak,y);
  if(c.warmup.ramping)ramp=i;
  const int old=c.heat;
  at(c,1000+i*1000,y);
  assert(c.heat<=80&&!c.fault&&c.pidMax==80);
  if(!c.pid){assert(ready&&i==ready+180&&c.cooling&&c.heat==0);break;}
  assert(abs(old-int(c.heat))<=10);
  if(c.preheatReady&&!ready)ready=i;
  if(ready)worstHold=std::max(worstHold,std::fabs(y-200));
 }
 std::cout<<"PID "<<kind<<" gain "<<gain<<" delay "<<delay<<" s; ramp "<<ramp<<" s; ready "<<ready<<" s; peak "<<peak<<" C; max hold error "<<worstHold<<" C"<<std::endl;
 assert(ramp>0&&ready>ramp&&ready<300&&peak<205&&worstHold<3&&c.cooling&&!c.pid);
}
int main(){
 for(int k:{0,1})for(double g:{3.,4.,5.})for(int d:{0,3,8})model(k,g,d);
 for(int limit:{50,70,80,100}){
  Core c;start(c,25,limit);
  for(int i=1;i<=12;i++){
   at(c,1000+i*1000,25+i);
   assert(c.heat==std::min({i*10,limit,80})&&c.drum&&c.fan>=30&&c.warmup.ramping);
  }
  c.tick(16001);assert(c.fault&&c.cooling&&!c.pid&&!c.heat&&!c.warmup.fast);
 }
 Core hot;start(hot,201);assert(!hot.warmup.ramping);
 at(hot,2000,201);assert(!hot.heat&&!hot.warmup.holdUntil);
 at(hot,9000,197);assert(!hot.preheatReady);
 for(int i=10;i<=25;i++){at(hot,i*1000,200);assert(hot.preheatReady==(i==25));}
 assert(hot.warmup.remaining(25000)==180);
 at(hot,26000,195);assert(!hot.preheatReady&&hot.warmup.remaining(26000)==179);
 for(int i=27;i<40;i++)at(hot,i*1000,200);
 at(hot,205000,200);assert(!hot.pid&&!hot.heat&&hot.cooling&&!hot.warmup.holdUntil);
 Core update;start(update);at(update,1700000,177);
 assert(update.command("PREHEAT;205;80;5",Source::Local,1700000).empty());
 at(update,1801000,180);assert(update.cooling&&!update.heat&&!update.preheating);
 Core charge;start(charge);for(int i=2;i<=12;i++)at(charge,i*1000,30);
 assert(charge.mark(Charge,13000)&&charge.manual==80&&!charge.pid&&!charge.warmup.fast&&!charge.warmup.holdUntil);
 Core limit;start(limit);at(limit,2000,221);assert(limit.cooling&&limit.fault&&!limit.heat);
 Core x;at(x,1000,25);
 for(const char*s:{"200;80","200;85;3","200;80;16","200;80;3.2","200;80;-1","200;80;nan","220.1;80;3","200;0;3;"})
  assert(!x.command(std::string("PREHEAT;")+s,Source::Local,1000).empty()&&!x.preheating);
 assert(x.command("PREHEAT;200;0;0",Source::Local,1000).empty()&&!x.warmup.ramping);
 std::cout<<"PASS: 18 synthetic models, timed hold, ramp and ceiling bounds, warm restart, total deadline, sensor loss, limit, Charge and cancellation\n";
}
