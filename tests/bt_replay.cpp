// Offline only. Input ms, raw ADC, initial BT, range and requested range.
#include "../main/core.hpp"
#include <cassert>
using namespace cubean;
int main(int argc,char**){
 Core c;unsigned n,h,q;unsigned long long ms;float t;
 while(scanf("%llu %u %f %u %u",&ms,&n,&t,&h,&q)==5){
  if(!c.lastRx){
   auto& d=c.decoder;d.prev=d.priorCurve=t;d.lastMs=ms;d.haveTime=true;d.high=q;d.fam=d.usedHigh=h;
   for(int k=0;k<2;k++){
    auto& o=c.obs[k];o.filter=d;o.filter.prev=o.filter.priorCurve=o.value.bt=k&&h?Decoder::calibrated(t):t;
   }
   c.lastRx=ms;c.temp=t;
   if(argc>1)assert(c.mark(Charge,ms));
  }else{
   uint8_t frame[11]={254,239,uint8_t(n>>8),uint8_t(n)};
   c.receive(frame,ms);
  }
  printf("%.6f %.6f %.6f %d %d %d\n",c.temp,c.obs[0].value.bt,c.obs[1].value.bt,c.obs[0].filter.guarded,c.decoder.high,c.decoder.usedHigh);
 }
}
