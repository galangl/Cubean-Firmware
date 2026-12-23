#include "main/core.hpp"
#include <cassert>
#include <iostream>
using namespace cubean;
int main(){
 Core c;
 std::vector<DecoderLog::Row> rows(DecoderLog::Capacity);
 c.trace.rows=rows.data();
 uint64_t now=5000;
 auto feed=[&](unsigned raw){
   uint8_t p[11]={0xfe,0xef,uint8_t(raw>>8),uint8_t(raw)};
   now+=250;c.receive(p,now);c.tick(now);
 };
 auto low=[](double t){return unsigned(std::round(4095/(1+std::exp((t-74.49)/24.65))));};
 auto high=[](double t){return unsigned(std::round((std::sin((162.93-t)/66.198)+1.4507)/.00063224));};
 feed(low(78)); assert(c.mark(Charge,now));
 for(int i=0;i<40&&!c.decoder.high;i++)feed(low(80.5));
 assert(c.decoder.high);
 auto held=c.temp;feed(low(67));assert(c.decoder.guarded&&c.temp==held);
 for(int i=0;i<16;i++)feed(high(81));
 assert(c.decoder.fam&&c.decoder.high);
 for(int i=0;i<40&&c.decoder.high;i++)feed(high(77.5));
 assert(!c.decoder.high);
 held=c.temp;feed(high(95));assert(c.decoder.guarded&&c.temp==held);
 for(int i=0;i<30;i++)feed(low(77));
 assert(!c.decoder.fam&&c.turning>=0&&c.turningTemp>76&&c.turningTemp<78);
 assert(c.trace.rows[c.trace.total-1].bt==c.temp);
 assert(c.samples[c.count-1].temp==c.turningTemp);
 assert(c.mark(Dry,now)&&c.eventTemps[Dry]==c.temp);
 std::string csv;DecoderLog::append(csv,rows[c.trace.total-1]);
 assert(std::count(csv.begin(),csv.end(),',')==11);
 assert(std::isfinite(c.ror));
 for(int i=0;i<390;i++)feed(c.decoder.high?high(std::min(150.,80.+.20*std::max(0,i-10))):low(81));
 assert(c.temp>145);
 feed(high(135));held=c.temp;feed(high(134));assert(held-c.temp>.9&&held-c.temp<1.01);
 c.heat=50;feed(0);assert(c.fault&&!c.heat&&!c.fresh(now)&&!c.packet(now)[4]);
 feed(4095);assert(!c.fresh(now)&&!c.heat);
 std::cout<<"PASS: both range transitions, TP, CSV, RoR, charge decline, invalid ADC heat cutout\n";
}
