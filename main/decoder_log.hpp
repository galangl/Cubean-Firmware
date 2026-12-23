#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
namespace cubean {
struct DecoderLog {
 // One writer under coreMutex. Storage owned by runtime for the boot.
 struct Row {
  uint32_t ms,seq;
  float bt,rate;
  uint16_t raw;
  uint8_t kind,heat,fan,range,request,guarded,valid;
 };
 enum Kind {Packet,Start,DryEnd,FirstStart,FirstEnd,SecondStart,Dropped,Reset,Limit};
 static constexpr unsigned Capacity=18008;
 Row *rows=nullptr;
 unsigned total=0,lost=0;
 void add(Row r){
  if(!rows)return;
  // Reserve slots for milestones even if serial cadence exceeds 5 Hz.
  if(total>=Capacity||(r.kind==Packet&&total>=Capacity-7)){++lost;return;}
  rows[total++]=r;
 }
 static constexpr const char *header="elapsed_ms,event,rx_seq,raw_adc,status,curve,next_request,corrected_C,corrected_RoR_C_min,heat_pct,fan_pct,corrected_guard\r\n";
 static void append(std::string& out,const Row& r){
  static const char* const events[]={"packet","charge","dry_end","fc_start","fc_end","sc_start","drop","new_roast","time_limit"};
  char buf[128];
  std::snprintf(buf,sizeof buf,"%u,%s,%u,",unsigned(r.ms),events[r.kind],unsigned(r.seq));out+=buf;
  if(r.kind==Packet||r.valid){std::snprintf(buf,sizeof buf,"%u",unsigned(r.raw));out+=buf;}
  if(r.valid){
   out+=r.range?",ok,high,":",ok,low,";
   out+=r.request?"high":"low";
  }else out+=r.kind==Packet?",invalid,,":",stale,,";
  auto field=[&](float x){out+=',';if(r.valid&&std::isfinite(x)){std::snprintf(buf,sizeof buf,"%.4f",double(x));out+=buf;}};
  field(r.bt);field(r.rate);
  std::snprintf(buf,sizeof buf,",%u,%u,%d\r\n",unsigned(r.heat),unsigned(r.fan),int(r.guarded));
  out+=buf;
 }
};
}
