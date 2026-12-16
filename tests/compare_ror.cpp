// Offline only. Compare the production 15-second RoR on linear ramps with
// a known slope and simulated NTC responses. No physical I/O or PT100 data.
#include "../main/core.hpp"
#include "../main/probe_log.hpp"
#include "decoder_0110.hpp"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <algorithm>
static float curve(unsigned raw,bool high){
 probe::Row r;
 r.rx=probe::Code::Good;r.ntc.family=high;
 r.ntc.frame[2]=raw>>8;r.ntc.frame[3]=raw&255;
 return r.curve();
}
static unsigned nearest(float t,bool hi){
 unsigned a=hi?2450:600,b=hi?3860:3400;
 while(b-a>1){
  unsigned mid=(a+b)/2;
  if(curve(mid,hi)>t)a=mid;else b=mid;
 }
 return std::abs(curve(a,hi)-t)<std::abs(curve(b,hi)-t)?a:b;
}
struct Stats {
 int n=0; double jump=0,back=0; float lastBT=0,lastRoR=0;
 double sum=0,peak=0;
 void add(double error){n++;sum+=error;peak=std::max(peak,error);}
 double mean()const{return sum/n;}
};
static Stats ramp(bool patched,float speed,float seam,int delay,int phase){
 cubean::Core sim;
 before0111::Decoder old;
 bool hi=speed<0;
 float initial=(hi?78.f:80.f)-speed*25.f;
 auto& d=sim.decoder;
 d.fam=d.usedHigh=d.high=old.fam=old.high=hi;
 d.prev=old.prev=initial;
 d.lastMs=old.lastMs=5000;d.haveTime=true;
 int wait=0,switched=0;
 Stats out;
 for(int ms=100;ms<=59000;ms+=100){
  uint64_t now=5000+ms;
  if(ms%300==0){
   const bool request=patched?d.high:old.high;
   if(hi!=request && ++wait>delay){hi=request;wait=0;switched++;}
   float temp=initial+speed*(ms*.001f);
   if(!hi)temp+=seam*std::clamp((temp-74.f)/4.f,0.f,1.f);
   auto count=nearest(temp,hi);
   if(patched){
    uint8_t frame[11]={0xfe,0xef,uint8_t(count>>8),uint8_t(count&255)};
    sim.receive(frame,now);
   }else{
    sim.temp=old.decode(count,-1,now);sim.lastRx=now;
   }
  }
  if(ms>=1000 && (ms-phase)%1000==0){
   sim.tick(now);assert(!sim.fault);
   if(ms>=22000 && ms<59000){
    assert(std::isfinite(sim.ror));
    if(out.n>0){
     out.jump=std::max(out.jump,double(std::abs(sim.ror-out.lastRoR)));
     out.back=std::max(out.back,double((speed>0?-1:1)*(sim.temp-out.lastBT)));
    }
    out.lastBT=sim.temp;out.lastRoR=sim.ror;
    out.add(std::fabs(sim.ror-speed*60.f));
   }
  }
 }
 assert(switched==1&&out.n==37);
 return out;
}
int main(){
 std::puts("Synthetic constant slopes, 300 ms RX, 1 s sample, 15 s RoR. No hardware data.");
 std::puts("Mean absolute RoR error (C/min), 37 readings per run near and after the nominal switch.");
 Stats v0,v1;int better=0,worse=0;double maxIncrease=0;
 Stats dirBase[2],dirPatch[2],jump0[2],jump1[2],peak0[2],peak1[2],back0[2],back1[2];int dirWorse[2]={};
 for(float seam:{0.f,.5f,1.f}){
  Stats a,b;
  for(float speed:{.08f,.3f,.75f,1.f})for(int dir:{-1,1})
   for(int delay=0;delay<=3;delay++)for(int phase:{0,100,200}){
    auto x=ramp(false,dir*speed,seam,delay,phase),y=ramp(true,dir*speed,seam,delay,phase);
    int slot=dir>0;dirBase[slot].add(x.mean());dirPatch[slot].add(y.mean());
    jump0[slot].add(x.jump);jump1[slot].add(y.jump);
    peak0[slot].add(x.peak);peak1[slot].add(y.peak);
    back0[slot].add(x.back);back1[slot].add(y.back);
    dirWorse[slot]+=y.mean()-x.mean()>1.e-5;maxIncrease=std::max(maxIncrease,y.mean()-x.mean());
    a.add(x.mean());b.add(y.mean());v0.add(x.mean());v1.add(y.mean());
    better+=x.mean()-y.mean()>1.e-5;worse+=y.mean()-x.mean()>1.e-5;
   }
  std::printf("Low-curve error up to +%.1f C, %d cases, v0.11.0 %.3f, v0.11.1 %.3f\n",seam,a.n,a.mean(),b.mean());
 }
 std::printf("All %d cases, v0.11.0 %.3f, v0.11.1 %.3f. Improved %d, worse %d, tied %d.\n",v0.n,v0.mean(),v1.mean(),better,worse,v0.n-better-worse);
 for(int i=0;i<2;i++)std::printf("%s v0.11.0 %.3f, v0.11.1 %.3f, worse on %d of %d cases.\n",i?"Heating":"Cooling",dirBase[i].mean(),dirPatch[i].mean(),dirWorse[i],dirBase[i].n);
 std::printf("Largest increase in an individual run's mean absolute error %.3f C/min.\n",maxIncrease);
 for(int i=0;i<2;i++){
  std::printf("%s mean largest one-second RoR change %.3f -> %.3f C/min, mean peak RoR error %.3f -> %.3f C/min, worst one-second BT reversal %.3f -> %.3f C.\n",i?"Heating":"Cooling",jump0[i].mean(),jump1[i].mean(),peak0[i].mean(),peak1[i].mean(),back0[i].peak,back1[i].peak);
  assert(jump1[i].mean()<jump0[i].mean() && peak1[i].mean()<peak0[i].mean() && back1[i].peak<back0[i].peak);
 }
 assert(v0.n==288);
}
