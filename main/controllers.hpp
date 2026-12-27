#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "vendor/pid_v1/Arduino.h"
#include "vendor/pid_v1/PID_v1.h"
namespace cubean {
enum class ControllerKind { Cubean=0, Standard=1, Adrc=2 };
inline const char* controllerName(ControllerKind kind){
 switch(kind){case ControllerKind::Cubean:return "Cubean PID";case ControllerKind::Standard:return "PID_v1 standard";case ControllerKind::Adrc:return "LADRC experimental";}return "Unknown";
}
struct ControlSettings {
 uint32_t version=1;int kind=0;
 float periodMs=1000,b0=0,wc=.03f,wo=.15f,preheatFan=30,readyBand=2,readySeconds=15,timeoutMinutes=30;
 bool valid()const{
  return version==1&&kind>=0&&kind<=2&&std::isfinite(periodMs)&&periodMs>=500&&periodMs<=2000&&periodMs==std::floor(periodMs)&&
   std::isfinite(b0)&&b0>=0&&b0<=10&&(b0==0||b0>=.0001f)&&
   std::isfinite(wc)&&wc>=.001f&&wc<=.1f&&std::isfinite(wo)&&wo>=wc&&wo<=.5f&&wo*periodMs/1000<=.5f&&
   std::isfinite(preheatFan)&&preheatFan>=10&&preheatFan<=100&&preheatFan==std::floor(preheatFan)&&
   std::isfinite(readyBand)&&readyBand>=.5f&&readyBand<=5&&std::isfinite(readySeconds)&&readySeconds>=5&&readySeconds<=120&&
   std::isfinite(timeoutMinutes)&&timeoutMinutes>=5&&timeoutMinutes<=60;
 }
};
// Fast warm-up is a one-way ramp, then the selected controller. It never
// overrides the configured power ceiling or changes any controller tuning.
struct PreheatPlan {
 static constexpr int MaxMinutes=15;
 // Opt-in local preheat. No stored change to roast gains or power limits.
 bool predictive=false;
 // Volatile preheat-only PI. Never edit the calibration or raise pidMax.
 bool quick=false;
 float quickTrim=0,quickBias=0;
 float quickCoast(float slew,float applied)const{
  return std::max(0.f,rise)*(16.f+.5f*applied/slew);
 }
 float quickStep(float gap,float slew,float applied,float dt,float cap,float kp){
  const float e=gap-quickCoast(slew,applied);
  // Leave 4% headroom on estimated maintenance power. Unwind positive
  // trim twice as fast as we accumulate it when coasting above target.
  const float u=.96f*quickBias+std::min(2.1f,kp)*e+quickTrim;
  ramping=u>=cap;
  if(std::fabs(e)<8&&((e>0&&u<cap)||(e<0&&u>0)))
   quickTrim=std::clamp(quickTrim+(e < 0 ? .012f : .006f)*dt*e,-15.f,15.f);
  return std::round(std::clamp(u,0.f,cap));
 }
 float horizon(float slew,float applied)const{
  // Nominal thermal lag plus half the time to shed current output.
  // This is a design assumption, not a measured sTune delay.
  return 16.f+.5f*applied/slew;
 }
 float forecast(float slew,float applied)const{
  return std::max(0.f,rise)*horizon(slew,applied);
 }
 bool settled()const{return !ramping && std::fabs(rise)<=.05f;}
 bool preferFast=true,fast=false,ramping=false;
 int preferredMinutes=3,minutes=0;
 uint64_t holdUntil=0,lastReading=0;
 float lastBT=0,rise=0,peakRise=0;
 void clear(){quick=false;quickTrim=quickBias=0;predictive=false;minutes=0;fast=ramping=false;holdUntil=lastReading=0;rise=peakRise=0;}
 void start(bool useFast,float gap,float bt,uint64_t stamp){
  clear();fast=useFast;ramping=fast&&gap>12;lastBT=bt;lastReading=stamp;
 }
 void observe(float bt,uint64_t stamp){
  if(stamp<=lastReading)return;
  float dt=(stamp-lastReading)*.001f;
  // Use fresh sensor timestamps, not UI or PID update cadence.
  rise+=(std::clamp((bt-lastBT)/dt,-10.f,10.f)-rise)*dt/(3.f+dt);
  lastBT=bt;lastReading=stamp;
 }
 float limit(float configured)const{return fast?std::min(80.f,configured):configured;}
 // Estimate the fraction of ramp power already offset by thermal losses.
 // This bounded initial bias is discarded at the end of each preheat.
 float bias(float actual)const{
  if(peakRise<.01f)return 0;
  return actual*std::clamp(1.f-rise/peakRise,.25f,.75f);
 }
 float projectedRise(float slew,float applied)const{
  return std::max(0.f,rise)*(6.f+.5f*applied/slew);
 }
 uint32_t remaining(uint64_t now)const{return holdUntil>now?(holdUntil-now+999)/1000:0;}
};
// PID_v1 owns pointers; rebinding preserves independent instances when Core is copied.
struct StandardPid {
 double input=0,output=0,target=200;PID library{&input,&output,&target,0,0,0,0};
 StandardPid(){library.SetMode(1);library.SetMode(0);}
 StandardPid(const StandardPid&o):input(o.input),output(o.output),target(o.target),library(o.library){library.Rebind(&input,&output,&target);}
 StandardPid&operator=(const StandardPid&o){if(this!=&o){input=o.input;output=o.output;target=o.target;library=o.library;library.Rebind(&input,&output,&target);}return *this;}
 void begin(double y,double r,double applied,double kp,double ki,double kd,double limit,int period,uint64_t now,double lower=0){
  cubean_pid_clock::now=uint32_t(now);input=y;target=r;output=applied;
  library.SetMode(0);library.SetControllerDirection(0);library.SetSampleTime(period);library.SetTunings(kp,ki,kd);library.SetOutputLimits(lower,limit);library.SetMode(1);
 }
 double step(double y,double r,double kp,double ki,double kd,double limit,int period,uint64_t now,double lower=0){
  cubean_pid_clock::now=uint32_t(now);input=y;target=r;library.SetSampleTime(period);library.SetTunings(kp,ki,kd);library.SetOutputLimits(lower,limit);library.Compute();return output;
 }
};
// First-order linear ADRC. ESO receives the actual limited heater percentage.
// z1: estimated temperature (C); z2: total disturbance (C/s).
struct Ladrc {
 double z1=0,z2=0;
 void begin(double y,double r,double applied,const ControlSettings&c){z1=y;z2=c.wc*(r-y)-c.b0*applied;}
 double step(double y,double r,double applied,double dt,const ControlSettings&c){
  const int n=std::max(1,int(std::ceil(dt/.05)));const double h=dt/n;
  for(int i=0;i<n;i++){
   const double error=z1-y;
   z1+=h*(z2+c.b0*applied-2*c.wo*error);
   z2-=h*c.wo*c.wo*error;
  }
  if(!std::isfinite(z1)||!std::isfinite(z2)||std::fabs(z1)>1000||std::fabs(z2)>1000||c.b0<=0)return NAN;
  return (c.wc*(r-z1)-z2)/c.b0;
 }
};
inline bool parseControlNumbers(const std::string&s,float *values,size_t count){
 size_t pos=0;
 for(size_t i=0;i<count;i++){
  size_t end=s.find(';',pos);if((i+1<count)==(end==std::string::npos))return false;
  std::string token=s.substr(pos,end==std::string::npos?end:end-pos);if(token.empty())return false;
  char*tail;values[i]=std::strtof(token.c_str(),&tail);if(tail==token.c_str()||*tail||!std::isfinite(values[i]))return false;
  pos=end+1;
 }
 return true;
}
}
// Do not leak the Arduino library's generic macro names into ESP/LVGL headers.
#undef AUTOMATIC
#undef MANUAL
#undef DIRECT
#undef REVERSE
#undef P_ON_M
#undef P_ON_E
#undef LIBRARY_VERSION
