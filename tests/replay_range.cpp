#include "../main/core.hpp"
#include "decoder_0110.hpp"
#include <cstdio>
#include <cassert>
// Replay uses the same recorded UART timestamps on both versions. Initial
// curve and filtered value come from the first row, which may start hot.
int main(){
 before0111::Decoder a;cubean::Decoder b;
 int n,raw,fam,hi;unsigned long long ms;float bt;
 while(scanf("%d %llu %d %d %d %f", &n,&ms,&raw,&fam,&hi,&bt)==6){
  if(n==0){
   a=before0111::Decoder{};b=cubean::Decoder{};
   a.prev=b.prev=bt;a.lastMs=b.lastMs=ms;a.fam=b.fam=b.usedHigh=fam;
   a.high=b.high=hi;b.haveTime=true;
  }else {a.decode(raw,-1,ms);b.decode(raw,-1,ms);}
  assert(std::isfinite(b.prev)&&std::fabs(b.applied)<=1.50001f);
  printf("%.6f %.6f %d %.6f %d\n",a.prev,b.prev,b.usedHigh,b.applied,b.guarded);
 }
}
