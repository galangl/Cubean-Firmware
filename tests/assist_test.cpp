#include "../main/core.hpp"
#include <cassert>
#include <iostream>
#include <memory>
#include <deque>
using namespace cubean;
void healthy(Core&c,uint64_t t,float bt=25){c.temp=bt;c.lastRx=t;}
RoastProfile plan(){RoastProfile p;p.count=3;p.trackAfter=60;p.maxSeconds=180;p.heatLimit=50;strcpy(p.id,"test");strcpy(p.name,"Test profile");p.points[0]={0,160,30,30};p.points[1]={60,100,40,30};p.points[2]={180,180,30,40};return p;}
int main(){
 auto c=std::make_unique<Core>();healthy(*c,1000);auto p=plan();assert(p.valid());assert(c->assist.stage(*c,p).empty());assert(c->heat==0);assert(c->mark(Charge,1000));assert(c->assist.start(*c,1000).empty());healthy(*c,2000);c->tick(2000);assert(c->heat==10);assert(c->command("OT2;43",Source::Local,2000).empty());assert(c->assist.profileState==ProfileState::Paused);auto h=c->heat;healthy(*c,3000);c->tick(3000);assert(c->heat==h&&c->fan==43&&!c->pid);assert(c->assist.start(*c,3000,true).empty());c->command("ESTOP",Source::Local,3000);assert(!c->assist.start(*c,3000,true).empty());assert(c->heat==0&&c->cooling);
 c=std::make_unique<Core>();healthy(*c,1000);assert(c->assist.stage(*c,p).empty());c->mark(Charge,1000);c->assist.start(*c,1000);healthy(*c,182000,180);c->tick(182000);assert(c->heat==0&&c->cooling&&c->running&&c->events[Drop]<0);assert(c->assist.profileState==ProfileState::Ended);
 c=std::make_unique<Core>();healthy(*c,1000);CalibrationPlan cp;auto original=c->kp;assert(c->assist.calibrate(*c,cp,1000).empty());c->command("OT1;5",Source::Local,1000);assert(c->assist.calState==CalibrationState::Cancelled&&c->kp==original);
 // Full closed-loop scenarios and holdout accuracy are in thermal_test.cpp.
 c=std::make_unique<Core>();healthy(*c,1000);assert(c->assist.calibrate(*c,cp,1000).empty());for(uint64_t t=1010;t<3000000&&c->assist.calBusy();t+=10){healthy(*c,t,25);c->tick(t);}assert(c->assist.calState==CalibrationState::Failed&&c->kp==original&&c->heat==0);assert(!c->assist.saveCandidate(*c).empty());
 c=std::make_unique<Core>();healthy(*c,1000);assert(c->assist.calibrate(*c,cp,1000).empty());c->tick(5001);assert(c->heat==0&&!c->assist.calBusy());
 c=std::make_unique<Core>();c->control.periodMs=500;c->slew=1;healthy(*c,1000);assert(c->assist.stage(*c,plan()).empty());c->mark(Charge,1000);c->assist.start(*c,1000);for(uint64_t t=1500;t<=6000;t+=500){healthy(*c,t);c->tick(t);}assert(c->heat==5);c->stop();assert(c->heat==0);
 p.points[1].sec=0;assert(!p.valid());p=plan();p.points[1].fan=0;assert(!p.valid());p=plan();p.points[1].bt=NAN;assert(!p.valid());
 std::cout<<"PASS assist: local run, manual override, endpoints, cancellation, flat/stale rejection, bounds\n";
}
