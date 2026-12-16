#include "../main/restart_trace.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace cubean::restart;
int main(){
 Store s;std::memset(&s,0xa5,sizeof s);assert(latest(s)==-1);
 std::memset(&s,0,sizeof s);Record r{};std::strcpy(r.firmware,"0.5.2");
 append(r,"MARK;DROP",0,1,720000);r.snapshot.heat=0;r.snapshot.cooling=1;r.snapshot.samples=720;
 commit(s,r);assert(latest(s)==0&&valid(s.slots[0]));
 r=s.slots[0];append(r,"COOL;0",0,0,900000);commit(s,r);assert(latest(s)==1);
 r=s.slots[1];append(r,"COOL;0",0,1,900001);r.snapshot.cooling=0;commit(s,r);assert(latest(s)==0);
 // Reset during an incomplete write must preserve the preceding complete record.
 s.slots[1].magic=0;std::memset(s.slots[1].actions,0xa5,sizeof s.slots[1].actions);assert(latest(s)==0);
 auto good=s.slots[0];s.slots[0].snapshot.heat^=1;assert(latest(s)==-1);s.slots[0]=good;
 for(unsigned i=0;i<30;i++){r=s.slots[latest(s)];char b[48];std::snprintf(b,sizeof b,"Action %u",i);append(r,b,0,1,i);commit(s,r);}
 r=s.slots[latest(s)];assert(r.count==ActionCount&&std::strcmp(r.actions[0].label,"Action 22")==0&&std::strcmp(r.actions[7].label,"Action 29")==0);
 append(r,"A long action text that must be bounded and never cause an unterminated string\n",0,1,5000);seal(r);assert(valid(r)&&std::strlen(r.actions[7].label)==47);
 r.count=99;seal(r);assert(!valid(r));r.count=8;r.actions[0].label[47]='X';seal(r);assert(!valid(r));
 // Sequence wrap still selects the later record.
 std::memset(&s,0,sizeof s);r={};r.sequence=UINT32_MAX;seal(r);s.slots[0]=r;commit(s,r);assert(latest(s)==1&&s.slots[1].sequence==0);
 Crash c{};c.reason=4;c.traceAvailable=1;c.trace=s.slots[latest(s)];seal(c);assert(valid(c));
 c.trace.snapshot.heat=99;assert(!valid(c));c={};c.reason=9;seal(c);assert(valid(c));c.reason=99;seal(c);assert(!valid(c));
 std::printf("PASS: retained trace CRC, bounded action history, interrupted-write fallback, corruption rejection, sequence wrap, persisted reset-record validation (%zu bytes RTC)\n",sizeof(Store));
}
