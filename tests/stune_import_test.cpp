#include "../main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
int main(){
 Core c;auto&a=c.assist;Trace rows;
 Pulse p{60000,660000,30};PulseResponse response(p,1000,7);
 for(unsigned sec=0;sec<=1860;++sec){
  bool heating=sec>60&&sec<=660;
  rows.push_back({sec*1000,25.f+7.4f*response.at(p,sec*1000),uint8_t(heating?30:0),30,
     uint8_t(sec<=60?CalibrationState::Baseline:heating?CalibrationState::Step:CalibrationState::Observe),2});
 }
 uint64_t now=10000;c.lastRx=now;c.temp=45;c.slew=5;c.pidMax=80;
 for(int i=0;i<5;i++){
  auto bad=rows;
  if(i==0)bad[255].heat=0;
  if(i==1)bad[600].fan=33;
  if(i==2)bad[90].bt=NAN;
  if(i==3)bad.resize(1800);
  if(i==4)bad[4].ms=0;
  assert(!a.importTrace(c,now,bad).empty()&&c.canIdle()&&!a.runId);
 }
 assert(a.importTrace(c,now,rows).empty());
 assert(a.calState==CalibrationState::Fit&&!c.heat&&!c.pid);
 while(a.calState==CalibrationState::Fit){
  now+=10;c.lastRx=now;a.tickCalibration(c,now);
  assert(!c.heat&&!c.pid&&!a.canSave());
 }
 for(auto&w:a.failures)std::cerr<<w<<std::endl;
 assert(a.canVerify(c,now)&&!a.canSave());
 assert(a.cancelCalibration(c).empty()&&!c.heat&&!c.pid&&!a.canSave());
 std::cout<<"PASS supervised trace import and cancellation\\n";
}
