#pragma once
// Portable, measurement-only state machine. All times are monotonic milliseconds.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
namespace probe {
struct Wizard {
 enum Plan:unsigned {Off,Quick,Full};
 static constexpr unsigned quick[]={80,110,150};
 static constexpr unsigned full[]={40,60,70,75,78,80,82,85,90,100,110,120,130,140,150,170,190,200};
 static constexpr unsigned N=sizeof(full)/sizeof(full[0]);
 static constexpr float tolerance=1.5f;
 unsigned plan=Off,index=0,done=0,skipped=0;
 unsigned ends[N]{},starts[N]{};
 unsigned first=0;
 uint64_t entered=0,hold=0,last=0;
 float minP=0,maxP=0,minB=0,maxB=0;
 bool valid=false,inBand=false;
 unsigned count()const{return plan==Quick?3:plan==Full?N:0;}
 unsigned targetAt(unsigned i)const{return i<count()?(plan==Quick?quick[i]:full[i]):0;}
 unsigned target()const{return targetAt(index);}
 bool finished()const{return plan&&index>=count();}
 bool ready()const{return target()&&ends[index];}
 unsigned dwell()const{
  unsigned t=target();
  return plan==Quick?600:((t>=75&&t<=85)||t==110||t==120)?420:300;
 }
 unsigned seconds(uint64_t since)const{return since&&last>=since?unsigned((last-since)/1000):0;}
 void reset(){entered=hold=last=0;valid=inBand=false;first=0;}
 void next(){
  if(!target())return;
  if(!ready())++skipped;
  ++index;reset();
 }
 void retry(){
  if(!target()||ready())return;
  reset();
 }
 bool sample(uint64_t now,unsigned row,float pt,float bt,bool paired,bool stable){
  if(!target()||ready())return false;
  if(last&&(now<=last||now-last>1500))reset();
  last=now;
  valid=paired&&std::isfinite(pt)&&std::isfinite(bt);
  inBand=valid&&std::fabs(pt-float(target()))<=tolerance;
  if(!inBand){entered=hold=0;return false;}
  if(!entered)entered=now;
  if(!stable){hold=0;return false;}
  if(hold){
   minP=std::min(minP,pt);maxP=std::max(maxP,pt);
   minB=std::min(minB,bt);maxB=std::max(maxB,bt);
   if(maxP-minP>.30f||maxB-minB>.30f)hold=0;
  }
  if(!hold){hold=now;first=row;minP=maxP=pt;minB=maxB=bt;}
  if(seconds(entered)<dwell()||seconds(hold)<120)return false;
  starts[index]=first;ends[index]=row;++done;return true;
 }
 void describe(char* out,size_t n)const{
  if(!plan){out[0]=0;return;}
  if(finished()){std::snprintf(out,n,"End: %u passed, %u skipped. Stop log and export.",done,skipped);return;}
  if(ready()){std::snprintf(out,n,"%u C complete. Rows %u-%u. Tap Next.",target(),starts[index],ends[index]);return;}
  std::snprintf(out,n,"%u/%u  %u C  |  %s  |  %u/%u s  |  Stable %u/120 s",
   index+1,count(),target(),!valid?"Wait for pair":!inBand?"Adjust fryer":"In range",
   std::min(seconds(entered),dwell()),dwell(),std::min(seconds(hold),120u));
 }
};
}
