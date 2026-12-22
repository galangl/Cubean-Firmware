#pragma once
#include "probe_wizard.hpp"
// Portable part of the paired logger. No controller or hardware dependencies.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
namespace probe {
constexpr unsigned Capacity=14400, MaxAgeMs=500, StableN=30;
struct Config {
 unsigned wires=4,rref=430,hz=60;
 bool valid() const {
  return wires>=2&&wires<=4&&(rref==430||rref==400)&&(hz==50||hz==60);
 }
};
enum class Code:uint8_t {Good,NoSPI,Fault,OutOfRange,NoRX,OldRX,BadRX,Slow};
inline const char *label(Code code){
 switch(code){
  case Code::Good:return "ok";
  case Code::NoSPI:return "check_spi";
  case Code::Fault:return "rtd_fault";
  case Code::OutOfRange:return "out_of_range";
  case Code::NoRX:return "no_packet";
  case Code::OldRX:return "stale";
  case Code::BadRX:return "rejected";
  case Code::Slow:return "slow_read";
 }
 return "unknown";
}
struct Reference {
 float c=NAN,ohms=NAN;
 int counts=-1;
 uint8_t fault=0;
 Code status=Code::NoSPI;
};
// IEC 60751 nominal Pt100, including the sub-zero term.
inline double resistance(double t){
 return 100.0*(1.0+3.9083e-3*t-5.775e-7*t*t+(t<0?-4.183e-12*(t-100)*t*t*t:0.0));
}
inline Reference convert(uint16_t reg,uint8_t fault,const Config& cfg){
 Reference r;
 r.counts=reg>>1;r.fault=fault;
 if((reg&1)||fault){r.status=Code::Fault;return r;}
 if(!cfg.valid()||r.counts==0||r.counts==32767){r.status=Code::OutOfRange;return r;}
 r.ohms=float(r.counts)*cfg.rref/32768.f;
 double low=-50,high=300;
 if(r.ohms<resistance(low)||r.ohms>resistance(high)){r.status=Code::OutOfRange;return r;}
 for(int i=0;i<25;++i){
  double mid=(low+high)/2;
  if(resistance(mid)<r.ohms)low=mid;else high=mid;
 }
 r.c=float((low+high)/2);r.status=Code::Good;return r;
}
// MAX31865 table 3, manual fault cycle followed by a fresh one-shot conversion.
// Verify the configuration each time so a floating/stuck input cannot look valid.
template<class Bus> Reference readMax(Bus &bus,const Config& cfg){
 if(!cfg.valid())return {};
 const uint8_t base=(cfg.wires==3?0x10:0)|(cfg.hz==50?1:0);
 auto finish=[&](Reference r){bus.write8(0,base);return r;};
 bus.write8(0,base|0x82);bus.wait(20);
 if(bus.read8(0)!=(base|0x80))return finish({});
 bus.write8(0,base|0x88);bus.wait(10);
 if(bus.read8(0)!=(base|0x88))return finish({});
 bus.write8(0,base|0x8c);bus.wait(20);
 if(bus.read8(0)!=(base|0x80))return finish({});
 Reference bad;
 bad.fault=bus.read8(7);
 if(bad.fault){bad.status=Code::Fault;return finish(bad);}
 bus.write8(0,base|0xa0);
 bus.wait(80);
 if(bus.read8(0)!=(base|0x80))return finish({});
 uint16_t value=bus.read16(1);
 uint8_t fault=bus.read8(7);
 if(bus.read8(0)!=(base|0x80))return finish({});
 return finish(convert(value,fault,cfg));
}
struct Packet {
 uint64_t at=0;
 uint32_t seq=0;
 float bt=NAN;
 uint8_t frame[11]{};
 bool family=false,requestHigh=false,panel=false;
 unsigned raw()const{return 256u*frame[2]+frame[3];}
};
struct Row{
 uint64_t tick=0,shotAt=0;
 Packet ntc;
 Reference pt;
 Code rx=Code::NoRX;
 bool steady=false;
 bool paired()const{return rx==Code::Good&&pt.status==Code::Good;}
 float delta()const{return paired()?ntc.bt-pt.c:NAN;}
 // Evaluate only the curve that the automatic Atom decoder selected, before
 // its rate limit and EMA. This computation never goes back to the controller.
 float curve()const{
  if(rx!=Code::Good||ntc.panel)return NAN;
  float raw=ntc.raw();
  if(ntc.family)return -66.198f*std::asin(std::clamp(.00063224f*raw-1.4507f,-1.f,1.f))+162.93f;
  float x=std::log(raw/(4095.f-raw));
  return 74.49f-24.65f*x-.24f*x*x*x;
 }
};
inline Row pair(const Packet&p,const Reference&r,uint64_t now,uint32_t prior){
 Row row;row.tick=now;row.pt=r;
 if(!p.seq)return row;
 row.ntc=p;
 if(p.seq==prior||p.at>now||now-p.at>MaxAgeMs)row.rx=Code::OldRX;
 else if(!std::isfinite(p.bt)||!p.raw()||p.raw()>=4095)row.rx=Code::BadRX;
 else row.rx=Code::Good;
 if(row.rx!=Code::Good)row.ntc.bt=NAN;
 return row;
}
// Align to the one-shot sampling edge. A newer frame may arrive during
// conversion. Prefer the nearest unused frame that still meets the age limit.
inline Row atShot(const Packet&before,const Packet&after,const Reference&pt,
                  uint64_t read,uint64_t shot,uint32_t prior){
 auto fresh=[&](const Packet&p){
  return p.seq&&p.seq!=prior&&p.at<=read&&read-p.at<=MaxAgeMs;
 };
 auto dist=[&](const Packet&p){return p.at>shot?p.at-shot:shot-p.at;};
 bool takeBefore=shot&&fresh(before)&&(!fresh(after)||dist(before)<dist(after));
 Row r=pair(takeBefore?before:after,pt,read,prior);
 r.shotAt=shot;
 return r;
}
inline bool stable(const Row* rows,unsigned count){
 if(count<StableN)return false;
 auto p=rows+count-StableN;
 float lo=p->ntc.bt,hi=lo,refLo=p->pt.c,refHi=refLo;
 for(unsigned i=0;i<StableN;++i){
  auto &r=p[i];
  if(!r.paired()||r.ntc.family!=p->ntc.family||r.ntc.panel!=p->ntc.panel||
     r.ntc.requestHigh!=p->ntc.requestHigh||(i&&r.tick-p[i-1].tick>1500))return false;
  lo=std::min(lo,r.ntc.bt);hi=std::max(hi,r.ntc.bt);
  refLo=std::min(refLo,r.pt.c);refHi=std::max(refHi,r.pt.c);
 }
 return hi-lo<=.30f&&refHi-refLo<=.30f;
}
enum class Storage:uint8_t {Memory,Writing,Saved,Error};
inline const char *storageName(Storage s){
 return s==Storage::Writing?"Writing SD":s==Storage::Saved?"Saved to SD":
   s==Storage::Error?"SD failed - use web CSV":"RAM only - use web CSV";
}
struct State {
 Wizard wizard;
 Config cfg;
 Row last;
 uint64_t started=0;
 unsigned run=0,total=0,pairs=0;
 double sum=0;
 bool active=false,stopping=false;
 Storage storage=Storage::Memory;
 const char *message="Ready";
 char file[52]{};
};
constexpr const char *Header="sample,elapsed_ms,pt_read_ms,rx_ms,rx_age_ms,rx_seq,packet_hex,ntc_raw,atom_family,next_request,atom_curve_C,ntc_C,pt_counts,pt_ohm,pt100_C,ntc_minus_pt100_C,ntc_status,pt_status,fault_hex,steady_30,wires,rref_ohm,filter_Hz,boot_id,run,pt_sample_ms,rx_minus_pt_ms";
constexpr unsigned LineSize=392;
inline bool csv(char (&out)[LineSize],unsigned index,const Row& r,const State& s,const char *boot){
 char pkt[33]{},rx[110]{},counts[12]{},v[5][24]{};
 auto decimal=[&](int i,float f){if(std::isfinite(f))std::snprintf(v[i],sizeof v[i],"%.4f",double(f));};
 const auto&p=r.ntc;
 if(p.seq){
  for(int i=0;i<11;i++)std::snprintf(pkt+3*i,4,i==10?"%02X":"%02X ",unsigned(p.frame[i]));
  std::snprintf(rx,sizeof rx,"%llu,%llu,%lu,%s,%u,%s,%s",
    (unsigned long long)p.at,(unsigned long long)(r.tick-p.at),(unsigned long)p.seq,pkt,p.raw(),
    p.panel?"panel":r.rx==Code::BadRX?"unknown":p.family?"high":"low",p.requestHigh?"high":"low");
 }else std::strcpy(rx,",,,,,,");
 if(r.pt.counts>=0)std::snprintf(counts,sizeof counts,"%d",r.pt.counts);
 decimal(0,r.curve());decimal(1,p.bt);decimal(2,r.pt.ohms);decimal(3,r.pt.c);decimal(4,r.delta());
 char edge[24]{},offset[24]{};
 if(r.shotAt){
  std::snprintf(edge,sizeof edge,"%llu",(unsigned long long)r.shotAt);
  if(p.seq)std::snprintf(offset,sizeof offset,"%lld",(long long)p.at-(long long)r.shotAt);
 }
 int n=std::snprintf(out,sizeof out,"%u,%llu,%llu,%s,%s,%s,%s,%s,%s,%s,%s,%s,0x%02X,%u,%u,%u,%u,%s,%u,%s,%s\n",
    index+1,(unsigned long long)(r.tick-s.started),(unsigned long long)r.tick,rx,v[0],v[1],counts,v[2],v[3],v[4],
    label(r.rx),label(r.pt.status),unsigned(r.pt.fault),unsigned(r.steady),s.cfg.wires,s.cfg.rref,s.cfg.hz,boot,s.run,edge,offset);
 return n>0&&unsigned(n)<sizeof out;
}
// The following objects and entry points are protected by the existing core mutex.
extern State state;
extern Row *rows;
bool start(Config cfg,bool confirmed,bool replace);
void stop();
void observe(const uint8_t *p,uint64_t now);
}
