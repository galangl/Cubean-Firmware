#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

// ARC is downstream of the production BT decoder. It never writes a sensor
// reading, PID state, output, NVS preset, session id, or a safety limit.
namespace cubean {
struct ArcModel {
 char id[25]{}, controller[65]{}, beans[64]{};
 float weight=0,charge=0,low=0,high=0,hMin=0,hMax=0,fMin=0,fMax=0;
 float loss=0,offset=0,bh=0,bf=0,rmse=0,trendRmse=0;
 uint32_t lh=0,lf=0,runs=0,tests=0;
 bool dual=false;
 bool valid()const{
  auto range=[](float x,float lo,float hi){return std::isfinite(x)&&x>=lo&&x<=hi;};
  return std::strlen(id)==24&&std::strspn(id,"0123456789abcdef")==24&&controller[0]&&beans[0]&&
   range(weight,1,5000)&&range(charge,1,240)&&range(low,60,210)&&range(high,low+10,220)&&
   range(hMin,0,95)&&range(hMax,hMin+5,100)&&range(fMin,10,100)&&range(fMax,fMin,100)&&
   range(loss,.0004f,.04f)&&range(offset,-4,4)&&range(bh,.0005f,.04f)&&lh>=2&&lh<=24&&
   (dual?(range(std::fabs(bf),.0003f,.03f)&&lf>=2&&lf<=24&&fMax-fMin>=5):
         (bf==0&&lf==0&&fMax-fMin<=1))&&runs>=2&&tests>=15&&range(rmse,0,2)&&
   range(trendRmse,.05f,100)&&rmse<=.9f*trendRmse;
 }
 bool supports(float t,float h,float f)const{
  return t>=low&&t<=high&&h>=hMin&&h<=hMax&&f>=fMin&&f<=fMax;
 }
 template<class C>bool matches(const C&c)const{
  return c.beans==beans&&std::fabs(c.weight-weight)<.05f;
 }
 float rate(float t,float h,float f)const{return offset-loss*t+bh*h+bf*f;}
};

struct Arc {
 ArcModel model;
 enum Mode:uint8_t {Observe,Heat,Hybrid};
 Mode mode=Observe;
 bool loaded=false,usingModel=false,optimizing=false;
 float bt15=NAN,bt30=NAN,bt60=NAN,ror30=NAN,trend=NAN,target30=NAN;
 int heatDelta=0,fanDelta=0,priorFan=0;
 uint32_t at=UINT32_MAX,fanChanged=0,session=0;
 uint64_t rx=0;
 const char *reason="Waiting for CHARGE";
 std::array<uint8_t,25> heat{},fan{};
 void clearTrim(){heatDelta=fanDelta=0;optimizing=false;}
 void disarm(){mode=Observe;clearTrim();fanChanged=0;priorFan=0;}
 void reset(const char*why){
  at=UINT32_MAX;rx=0;bt15=bt30=bt60=ror30=trend=target30=NAN;usingModel=false;
  reason=why;clearTrim();
 }
 void unload(){loaded=false;disarm();reset("Observer only");}
 void charge(uint32_t next){session=next;disarm();reset("Collecting BT history");}
 const char*modeName()const{return mode==Heat?"heat":mode==Hybrid?"hybrid":"observe";}
 template<class C,class P>void update(const C&c,uint64_t now,const P*p){
  if(!c.running||c.cooling||c.fault||!c.fresh(now)||c.maintenance||c.panelLive(now)){
   if(at!=UINT32_MAX||mode!=Observe){disarm();reset("Observer idle");}
   return;
  }
  const uint32_t sec=c.elapsed(now);
  if(session!=c.session)charge(c.session);
  if(sec==at)return;
  if(c.lastRx==rx||now-c.lastRx>1500){reset("Waiting for a new BT reading");rx=c.lastRx;return;}
  const int prevHeat=heatDelta,prevFan=fanDelta;
  const bool prevActive=optimizing;
  reset("Waiting for 15 seconds of BT");at=sec;rx=c.lastRx;
  if(sec<15||!c.count)return;

  // Timestamped least-squares slope. Hold the previous known command only
  // across a one-second bucket skip. Never fill missing BT readings.
  float sx=0,sy=0,sxy=0,sxx=0;int n=1;uint32_t span=0,covered=0;
  heat[0]=c.heat;fan[0]=c.fan;
  for(size_t i=c.count;i>0&&covered<24;--i){
   const auto&q=c.samples[i-1];
   if(q.sec>=sec)continue;
   uint32_t age=sec-q.sec;
   if(age>covered+2||q.cooling||!std::isfinite(q.temp))break;
   while(covered<age&&covered<24){++covered;heat[covered]=q.heat;fan[covered]=q.fan;}
   if(age<=15){
    float x=-float(age),y=q.temp-c.temp;
    sx+=x;sy+=y;sxy+=x*y;sxx+=x*x;span=age;++n;
   }
  }
  if(span<14||n<13){reason="BT history has gaps";return;}
  const float slope=(n*sxy-sx*sy)/(n*sxx-sx*sx);
  if(sec<90||!std::isfinite(slope)||slope<-.15f||slope>.85f){
   reason="Waiting for post-charge recovery";return;
  }
  trend=slope*60;bt15=c.temp+slope*15;bt30=c.temp+slope*30;
  bt60=c.temp+slope*60;ror30=trend;
  if(p&&sec+30<=p->points[p->count-1].sec)target30=p->at(sec+30).bt;
  reason="BT trend only";
  if(!loaded)return;
  auto &m=model;
  if(!m.matches(c)||!std::isfinite(c.eventTemps[0])||std::fabs(c.eventTemps[0]-m.charge)>5){
   reason="Batch or charge differs";return;
  }
  if(sec<120||covered<std::max(m.lh,m.lf)){reason="Waiting for model history";return;}
  for(uint32_t j=0;j<=std::max(m.lh,m.lf);++j){
   if(!m.supports(c.temp,heat[j],fan[j])){reason="Outside learned range";return;}
  }
  float v=c.temp,mid=0,end=0,rate=0;
  for(uint32_t k=0;k<60;++k){
   rate=m.rate(v,k<m.lh?heat[m.lh-k]:c.heat,k<m.lf?fan[m.lf-k]:c.fan);
   v+=rate;
   if(!std::isfinite(v)||rate<-.2f||rate>.85f||v<m.low||v>m.high){
    if(k<30){reason="Forecast leaves learned range";return;}
    v=NAN;break;
   }
   if(k==14)mid=v;
   if(k==29)end=v;
  }
  if(std::fabs(end-bt30)>std::max(5.f,3*m.rmse)){
   reason="Model disagrees with recent BT";return;
  }
  usingModel=true;reason="Model forecast at held outputs";
  if(prevActive&&mode!=Observe){
   heatDelta=prevHeat;fanDelta=prevFan;optimizing=true;reason="Predictive profile trim";
  }
  bt15=mid;bt30=end;bt60=v;ror30=m.rate(end,c.heat,c.fan)*60;
 }
 // Finite-set receding horizon. Simulate the reviewed schedule with the
 // current feedback offset, respecting the same heat trim, cap and slew.
 // The caller still applies the final safety bounds and slew limiter.
 template<class C,class P>void correct(const C&c,const P&p,uint32_t sec,float base,
                      double&desired,uint8_t&outFan,bool dry,bool cracked){
  const int lastFan=priorFan;priorFan=0;
  clearTrim();
  if(mode==Observe||!usingModel||sec!=at||!loaded)return;
  if(!std::isfinite(target30)){reason="Profile only near the endpoint";return;}
  const auto &m=model;
  const float cap=std::min(c.pidMax,p.heatLimit);
  if(!std::isfinite(desired)||base<1||desired<1||desired>cap||c.temp>=p.tempLimit-5||
     !m.supports(c.temp,desired,outFan)){reason="Profile only at control boundary";return;}
  if(!m.matches(c)){reason="Batch differs";return;}
  // Use one shared schedule for every option. No allocation on the control path.
  struct Step{float bt,h,f;};
  Step path[30];
  for(int k=0;k<30;k++){
   auto q=p.at(sec+k),t=p.at(sec+k+1);
   path[k]={t.bt,q.heat,std::floor(std::clamp(q.fan,p.fanMinimum,100.f))};
  }
  int maxFan=mode==Hybrid&&m.dual&&dry&&!cracked?2:0;
  const float bias=float(desired)-base;
  float best=INFINITY;
  for(int df=0;df<=maxFan;df++){
   if(df&&((sec<fanChanged+10&&df!=lastFan)||df>lastFan+1||outFan+df>m.fMax))continue;
   for(int dh=-3;dh<=3;dh++){
    if(std::fabs(bias+dh)>p.trim||desired+dh<0||desired+dh>cap)continue;
    if(dh>0&&(bt30>=p.tempLimit-5||c.temp>=c.setpoint+2||bt30>target30+1))continue;
    float v=c.temp,h=c.heat,score=.012f*dh*dh+.045f*df*df;
    bool eligible=true;
    for(int k=0;k<30;k++){
     float u=heat[m.lh>uint32_t(k)?m.lh-k:0];
     if(uint32_t(k)>=m.lh){
      float ref=path[k-m.lh].h;
      if(ref<1||ref+bias+dh>cap||ref+bias+dh<0){eligible=false;break;}
      h=std::clamp(ref+bias+dh,h-c.slew,h+c.slew);u=h;
     }
     float f=uint32_t(k)<m.lf?fan[m.lf-k]:path[k-m.lf].f+df;
     if(!m.supports(v,u,f)){eligible=false;break;}
     float rate=m.rate(v,u,f);
     v+=rate;
     if(!std::isfinite(v)||v>=p.tempLimit-2||v>m.high||v<m.low||rate<-.2f||rate>.85f){eligible=false;break;}
     if(k==9||k==19||k==29){
      float err=v-path[k].bt;
      float goal=(path[k].bt-(k==9?c.setpoint:path[k-10].bt))/10;
      score+=err*err+20*(rate-goal)*(rate-goal);
     }
    }
    if(eligible&&score<best){best=score;heatDelta=dh;fanDelta=df;}
   }
  }
  if(!std::isfinite(best)){reason="Profile only outside forecast limits";return;}
  if(fanDelta!=lastFan)fanChanged=sec;
  priorFan=fanDelta;desired+=heatDelta;
  outFan=uint8_t(std::min(100,int(outFan)+fanDelta));
  optimizing=true;reason="Predictive profile trim";
 }
};
}
