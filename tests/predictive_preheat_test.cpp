// Host regression using the real controller and synthetic temperature samples.
#include "../main/core.hpp"
#include <cassert>
#include <cstdio>
#include <deque>
using namespace cubean;
static constexpr auto plan="PREHEAT;200;80;0;PREDICT";
static void sample(Core& c,int t,float y){
 c.lastRx=1000+1000*t;c.temp=y;c.tick(c.lastRx);
}
static void begin(Core& c,float y=25){
 c.kp=1.292984f;c.ki=.0066f;c.kd=0;c.slew=5;c.pidMax=80;
 sample(c,0,y);
 assert(c.command(plan,Source::Local,1000).empty());
 assert(c.preheating&&c.warmup.predictive&&c.pid);
}
int main(){
 for(int start:{25,160})for(int gain:{3,4,5})for(int delay:{3,8,15}){
  Core c;begin(c,start);double y=start,peak=y;
  std::deque<int> q(delay,0);int ready=0;
  for(int i=1;i<=900;i++){
   int prev=c.heat;q.push_back(prev);y+=(25+gain*q.front()-y)/100.;q.pop_front();
   sample(c,i,y);peak=std::max(y,peak);
   assert(!c.fault&&c.pid&&c.heat<=80&&c.heat<=prev+5&&c.heat>=prev-10);
   if(c.preheatReady){
    assert(std::fabs(y-200)<=2&&std::fabs(c.warmup.rise)<=.05f);
    if(!ready)ready=i;
   }
  }
  assert(ready&&peak<202&&c.preheatReady);
 }
 Core c;begin(c,197);
 for(int i=1;i<=18;i++)sample(c,i,198+i*.15f);
 assert(!c.preheatReady);
 for(int i=19;i<=60;i++)sample(c,i,200);
 assert(c.preheatReady&&c.mark(Charge,c.lastRx)&&!c.warmup.predictive&&!c.pid);
 assert(c.kp==1.292984f&&c.ki==.0066f&&c.slew==5);
 for(auto cmd:{"ESTOP","OFF","PREHEAT;CANCEL","OT2;0","DRUM;0","PID;OFF"}){
  Core x;begin(x);sample(x,1,26);assert(x.heat);
  assert(x.command(cmd,Source::Local,2000).empty()&&!x.heat&&!x.pid&&!x.warmup.predictive);
 }
 for(int kind:{0,1,2}){
  Core x;begin(x);sample(x,1,26);
  if(kind==0)x.tick(5001);
  if(kind==1)sample(x,2,221);
  if(kind==2)sample(x,1800,175);
  assert(!x.pid&&!x.heat&&x.cooling&&!x.warmup.predictive);
 }
 Core x;sample(x,0,25);
 assert(!x.command(plan,Source::Web,1000).empty());
 assert(!x.command("PREHEAT;200;0;3;PREDICT",Source::Local,1000).empty());
 x.control.kind=1;assert(!x.command(plan,Source::Local,1000).empty());
 x.control.kind=0;x.pidMax=35;
 assert(x.command(plan,Source::Local,1000).empty());
 for(int i=1;i<20;i++){sample(x,i,25+i);assert(x.heat<=35);}
 assert(x.command("PREHEAT;200;80;0",Source::Local,x.lastRx).empty()&&!x.warmup.predictive);
 puts("PASS 18 predictive cases, dwell, charge, stop, faults, limits, mode isolation");
}
