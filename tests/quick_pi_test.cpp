#include "../main/core.hpp"
#include <cassert>
#include <deque>
#include <iostream>
using namespace cubean;
static void configure(Core& c,int ceiling){
 c.control.kind=1;c.pidMax=ceiling;c.slew=5;c.kp=5;c.ki=1.f/960;c.kd=0;
 c.control.b0=6.f/800;c.control.readySeconds=15;c.control.timeoutMinutes=30;
 auto &p=c.assist.saved.presets[0];c.assist.saved.presetCount=1;
 p=PidPreset::capture(c);p.verified=true;p.testedFan=30;p.limit=30;
 c.temp=20;c.lastRx=1000;
}
static int model(bool quick,int ceiling,int lag){
 Core c;configure(c,ceiling);auto initial=c.assist.saved;
 assert(c.command(quick?"PREHEAT;200;80;0;QUICK":"PREHEAT;200;80;0",Source::Local,1000).empty());
 std::deque<int> q(lag,0);double y=20,peak=20;int ready=0;
 for(int i=1;i<=1800;i++){
  int old=c.heat;q.push_back(old);y+=(20+6*q.front()-y)/800;q.pop_front();
  peak=std::max(y,peak);c.temp=y;c.lastRx=(i+1)*1000;c.tick(c.lastRx);
  assert(c.heat<=ceiling&&c.pidMax==ceiling&&!c.fault);
  if(c.pid)assert(std::abs(int(c.heat)-old)<=5);
  if(!ready&&c.preheatReady)ready=i;
  if(!c.pid||(ready&&i>=ready+180))break;
 }
 assert(!std::memcmp(&initial,&c.assist.saved,sizeof initial));
 if(ceiling==30)assert(!ready&&!c.heat&&c.cooling);
 else if(quick)assert(ready&&peak<202&&std::abs(y-200)<2);
 return ready;
}
int main(){
 for(int lag:{7,16,25}){
  model(true,30,lag);
  for(int cap:{50,60,80}){
   int fast=model(false,cap,lag),quick=model(true,cap,lag);
   assert(!fast||quick<fast);
  }
 }
 for(int k=0;k<6;k++){
  Core c;configure(c,60);const char *start="PREHEAT;200;80;0;QUICK";
  c.assist.saved.presets[0].verified=false;
  assert(!c.command(start,Source::Local,1000).empty()&&!c.heat);
  c.assist.saved.presets[0].verified=true;
  assert(!c.command("PREHEAT;220;80;0;QUICK",Source::Local,1000).empty());
  assert(c.command(start,Source::Local,1000).empty());
  c.lastRx=2000;c.tick(2000);assert(c.heat==5);
  if(k==0)c.tick(6000);
  if(k==1){c.temp=206;c.lastRx=3000;c.tick(3000);}
  if(k==2)assert(c.command("PREHEAT;CANCEL",Source::Local,2000).empty());
  if(k==3)assert(c.mark(Charge,2000)&&!c.manual);
  if(k==4)c.stop(true);
  if(k==5)assert(c.command("DRUM;0",Source::Local,2000).empty());
  assert(!c.pid&&!c.heat&&!c.warmup.quick);
  if(k<2)assert(c.fault&&c.cooling);
 }
 std::cout<<"PASS Quick PI limits, forecast, timeout, saved preset, charge and shutdown"<<std::endl;
}
