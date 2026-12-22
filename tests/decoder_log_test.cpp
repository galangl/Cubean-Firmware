#include "../main/core.hpp"
#include <cassert>
using namespace cubean;
int main(){
 Core a,b;
 std::vector<DecoderLog::Row> store(DecoderLog::Capacity);
 a.trace.rows=store.data();
 auto packet=[&](unsigned t,int adc){
  uint8_t frame[11]={254,239,uint8_t(adc>>8),uint8_t(adc)};
  for(auto c:{&a,&b}){c->receive(frame,t);c->tick(t);}
  assert(a.packet(t)==b.packet(t));
 };
 auto mark=[&](Event e,unsigned t){for(auto c:{&a,&b})assert(c->mark(e,t));};
 packet(1000,1900);assert(!a.trace.total);
 mark(Charge,1100);
 for(int i=1;i<=220;i++){
  packet(1100+300*i,i<40?1700:3500);
  if(i==70)mark(Dry,1100+300*i);
  if(i==100)mark(FCs,1100+300*i);
  if(i==110)mark(FCe,1100+300*i);
  if(i==140)mark(SCs,1100+300*i);
 }
 mark(Drop,68000);packet(69000,2000);
 assert(a.trace.total==226&&a.trace.lost==0);
 assert(store[0].ms==0&&store[225].kind==DecoderLog::Dropped);
 assert(std::isfinite(store[210].rate[2]));
 std::string csv=DecoderLog::header;
 for(unsigned i=0;i<a.trace.total;i++)DecoderLog::append(csv,store[i]);
 assert(std::count(csv.begin(),csv.end(),',')==227*18);
 std::fputs(csv.c_str(),stdout);
 mark(Charge,69100);assert(a.trace.total==1);
 packet(69200,0);assert(!store[1].valid&&a.fault);
 csv.clear();DecoderLog::append(csv,store[1]);assert(csv.find(",invalid,")!=std::string::npos&&std::count(csv.begin(),csv.end(),',')==18);
 for(unsigned i=0;i<20000;i++)a.trace.add({});
 assert(a.trace.lost>0);auto before=a.trace.total;
 a.trace.add(store[0]);assert(a.trace.total==before+1);
}
