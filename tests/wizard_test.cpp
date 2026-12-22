#include "../main/probe_log.hpp"
#include <cassert>
#include <iostream>
using namespace probe;
int main(){
 Wizard w;assert(!w.target()&&!w.sample(1000,1,80,81,true,true));
 for(unsigned plan:{1u,2u}){
  w={};w.plan=plan;unsigned row=0;
  while(!w.finished()){
   auto t=w.target(),dwell=w.dwell();
   for(unsigned j=0;j<=dwell;++j){
    ++row;assert(w.sample(1000ull*row,row,t,t+1,true,j>=29)==(j==dwell));
   }
   assert(w.ready()&&w.ends[w.index]==row&&w.starts[w.index]==row-dwell+29);
   assert(!w.sample(1000ull*row,row,t,t,true,true));w.next();
  }
  assert(w.done==w.count()&&!w.skipped&&row<Capacity);
 }
 w={};w.plan=Wizard::Quick;w.sample(1000,1,80,81,true,true);
 w.sample(2000,2,80,81.35,true,true);assert(w.hold==2000);
 w.sample(3000,3,80,81,true,false);assert(!w.hold&&w.entered==1000);
 w.sample(4000,4,82,81,true,true);assert(!w.entered);
 w.sample(5000,5,80,81,true,true);w.sample(7000,6,80,81,true,true);assert(w.entered==7000);
 w.sample(8000,7,NAN,81,false,false);assert(!w.entered&&!w.hold);
 w.sample(9000,8,80,81,true,true);w.retry();assert(!w.entered&&!w.hold);
 w.next();assert(w.skipped==1&&w.target()==110);w.next();w.next();w.next();assert(w.finished()&&!w.done&&w.skipped==3);
 std::cout<<"PASS both plans, stability, drift, missing pairs, skipped rows, restart and limits\n";
}
