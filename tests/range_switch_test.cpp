// Host tests of the production decoder. No hardware or real controller writes.
#include "../main/core.hpp"
#include "../main/probe_log.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>
using namespace cubean;
static Decoder at(bool hi, float bt, float rate=0){
 Decoder d;
 d.prev=bt;d.rate=rate;d.high=d.fam=d.usedHigh=hi;
 d.lastMs=5000;d.haveTime=true;d.priorCurve=bt;
 return d;
}
static float curve(unsigned raw,bool high){
 probe::Row r;r.ntc.frame[2]=raw>>8;r.ntc.frame[3]=raw&255;
 r.rx=probe::Code::Good;r.ntc.family=high;
 return r.curve();
}
// Closest count on each curve for a continuous synthetic sweep.
static unsigned countFor(float t,bool hi){
 unsigned a=hi?3000:1400,b=hi?3850:2400;
 while(b-a>1){unsigned mid=(a+b)/2;if(curve(mid,hi)>t)a=mid;else b=mid;}
 return std::abs(curve(a,hi)-t)<std::abs(curve(b,hi)-t)?a:b;
}
static void sweep(bool heating,int delay,float speed,float seam){
 float t=heating?72.f:88.f;
 Decoder d=at(!heating,t);
 bool physical=d.high;
 int wait=0,switches=0,changes=0;
 for(int i=1;i<=(int)(16.f/(speed*.3f));i++){
  if(d.high!=physical && ++wait>delay){physical=d.high;wait=0;switches++;}
  t+=(heating?1:-1)*speed*.3f;
  bool last=d.fam;
  // Small mismatch in the overlap, tapered to zero by 74 C.
  float actual=t+(physical?0.f:seam*std::clamp((t-74.f)/4.f,0.f,1.f));
  float before=d.prev;
  float y=d.decode(countFor(actual,physical),-1,5000+300*i);
  assert(std::isfinite(y)&&std::fabs(y-t)<2.0f);
  assert(std::fabs(y-before)<=.3601f && std::fabs(d.applied)<=1.5001f);
  if(last!=d.fam)changes++;
  if(std::fabs(t-79)<2.5f){
    // Reject a spurious full slew in the wrong direction.
    assert((heating?1:-1)*(y-before)>-.15f);
  }
 }
 assert(switches==1&&changes==1&&d.fam==heating&&d.high==heating);
 assert(!d.applied);
}
int main(){
 // First response: select the credible curve without defeating confirmation.
 auto c=at(true,77.91f,-.2f);c.high=false;
 float y=c.decode(1870,-1,5300);
 assert(!c.usedHigh&&c.fam&&c.pendingCnt==1&&c.applied<0&&y<77.91f);
 float y2=c.decode(1874,-1,5600);assert(y2<y&&!c.fam&&c.pendingCnt==0);
 float rem=std::fabs(c.applied);
 for(int n=1;n<50;n++){
  c.decode(1874,-1,5600+n*300);
  assert(std::fabs(c.applied)<=rem+.0001f);rem=std::fabs(c.applied);
 }
 assert(!c.applied&&std::fabs(c.prev-curve(1874,false))<.05f);
 // A real reversal must pass through. The decoder is not a directional lock.
 c=at(true,77.91f,-.2f);c.high=false;
 c.decode(1870,-1,5300);c.decode(1868,-1,5600);
 float low=c.prev;for(int i=1;i<=5;i++)c.decode(1868-i*10,-1,5600+i*300);
 assert(c.prev>low+.45f);
 auto w=at(false,80.09f,.2f);w.high=true;
 assert(w.decode(3791,-1,5300)>80.09f&&w.usedHigh&&!w.fam);
 w.decode(3787,-1,5600);assert(w.fam&&w.high);
 // A rising mismatch fades quickly even if travel stops.
 w=at(false,80.1f,.15f);w.high=true;
 w.decode(3802,-1,5300);assert(w.usedHigh&&w.applied>0&&w.applied<=1.f&&w.prev<80.1f);
 for(int n=1;n<=10;n++)w.decode(3802,-1,5300+300*n);
 assert(!w.applied);
 // A suspect rising-transition sample can be suppressed only once.
 w=at(false,79.95f,.3f);w.priorCurve=80.16f;
 assert(w.decode(2227,-1,5300)==79.95f&&w.guarded);
 assert(w.decode(2227,-1,5600)<79.95f&&!w.guarded);
 w=at(false,79.95f,.3f);w.priorCurve=80.16f;
 w.decode(2227,-1,5300);assert(w.decode(3783,-1,5600)>79.95f&&w.usedHigh);
 assert(!w.guarded);
 // An isolated cross-family sample must not commit the new family.
 c=at(true,78.1f,-.2f);c.decode(1870,-1,5300);
 c.decode(3810,-1,5600);assert(c.fam&&c.usedHigh&&!c.pendingCnt&&!c.applied);
 // Neither stale tracking nor invalid ADC words can drive a transfer.
 c=at(true,77.8f,-.2f);c.high=false;c.decode(1870,-1,5300);assert(c.applied);
 c.decode(1874,-1,7101);assert(!c.applied&&!c.guarded);
 for(unsigned bad:{0,4095,65535}){
  c=at(true,77.8f,-.2f);c.high=false;c.decode(1870,-1,5300);
  assert(std::isnan(c.decode(bad,-1,5350))&&!c.applied&&!c.pendingCnt);
 }
 c=at(true,77.8f,-.2f);c.high=false;c.decode(1870,-1,5300);
 assert(std::fabs(c.decode(2000,0x30,5400)-curve(2000,true))<.001f&&!c.applied);
 c=at(false,78.5f,.2f);
 assert(c.decode(1900,-1,5000)==78.5f);
 // Boot near the request point. Even the first two frames can use different curves.
 Decoder boot;float a=boot.decode(1809,-1,0);
 assert(boot.high&&boot.decode(3791,-1,300)>a&&boot.usedHigh&&!boot.fam);
 boot.decode(3791,-1,600);assert(!boot.fam);
 boot.decode(3791,-1,1500);assert(boot.fam);
 for(int delay=0;delay<=3;++delay)for(float rate:{.08f,.3f,.75f,1.f})
  for(float seam:{0.f,.5f,1.f})for(bool dir:{false,true})sweep(dir,delay,rate,seam);
 // A hot signal outside the band receives the exact original curve.
 for(int raw=1100;raw<=3500;raw++){
  const float value=curve(raw,true);
  auto h=at(true,value);float out=h.decode(raw,-1,5300);
  assert(std::fabs(out-value)<.0001f&&!h.applied&&!h.guarded&&h.high);
 }
 Core core;core.decoder=at(true,77.8f,-.1f);core.decoder.high=false;
 uint8_t f[11]={0xfe,0xef,7,78};core.receive(f,5300);core.heat=40;
 assert(core.fresh(5300)&&core.decoder.applied);f[2]=f[3]=0;core.receive(f,5600);
 assert(core.fault&&!core.fresh(5600)&&!core.heat&&core.cooling);
 std::cout<<"PASS switch confirmation, outlier recovery, reversals, signal gaps, panel input, invalid ADC, 96 simulated sweeps at 300 ms, 2401 upper-curve checks and fault shutdown\n";
}
