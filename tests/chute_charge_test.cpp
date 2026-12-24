#include "../main/core.hpp"
#include <cassert>
using namespace cubean;
static Core c;
static void init(){
 c=Core{}; c.temp=199; c.lastRx=1000; c.drum=2;
}
static std::string remote(){
 return c.webCommand("MARK;CHARGE",c.controlEpoch,c.controlRevision,1000);
}
int main(){
 init();
 assert(c.command("MARK;Charge",Source::Local,1000).empty());
 assert(c.takeChuteRequest(1020)&&!c.takeChuteRequest(1040));
 assert(!remote().empty()&&!c.takeChuteRequest(1060));
 init(); c.owner=Source::Ble;
 assert(!c.webCommand("MARK;CHARGE",c.controlEpoch,c.controlRevision+1,1000).empty());
 assert(!c.takeChuteRequest(1000));
 assert(remote().empty()&&c.running);
 assert(!remote().empty());
 assert(c.takeChuteRequest(1020)&&!c.takeChuteRequest(1040));
 init(); assert(remote().empty()); assert(!c.takeChuteRequest(1251));
 init(); assert(remote().empty()); c.stop(false); assert(!c.takeChuteRequest(1020));
 init(); assert(remote().empty()); assert(c.mark(Drop,1010)); assert(!c.takeChuteRequest(1020));
 init(); assert(remote().empty()); c.command("NEWROAST",Source::Local,1010); assert(!c.takeChuteRequest(1020));
 init(); c.owner=Source::Ble; assert(c.command("MARK;CHARGE",Source::Ble,1000).empty()); assert(!c.takeChuteRequest(1001));
 for(int i=0;i<5;i++){
  init(); assert(remote().empty());
  if(i==0)c.drum=0;
  if(i==1)c.fault=true;
  if(i==2)c.cooling=true;
  if(i==3)c.maintenance=true;
  if(i==4)c.temp=NAN;
  assert(!c.takeChuteRequest(1020));
 }
}
