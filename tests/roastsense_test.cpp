#include "roastsense.hpp"
#include "roast_file.hpp"
#include <cassert>
#include <vector>
#include <string>

int main(int argc,char**argv){
 using namespace rsp;
 const uint8_t adv[]={2,1,6,4,9,'R','S','P'};
 assert(advertised(adv,sizeof adv));
 assert(!advertised(adv,sizeof adv-1));
 uint8_t uuid[]={17,7,0x2d,0x71,0xa2,0x59,0xb4,0x58,0xc8,0x12,0x99,0x99,0x43,0x95,0x12,0x2f,0x46,0x59};
 assert(advertised(uuid,sizeof uuid));
 const std::array<uint8_t,10> curve={253,250,1,128,1,2,16,16,250,253};
 const std::array<uint8_t,10> start={253,250,1,128,2,2,17,1,250,253};
 const std::array<uint8_t,10> stop ={253,250,1,128,3,2,17,2,250,253};
 assert(request(Command::Curve,1)==curve&&request(Command::Start,2)==start&&request(Command::Stop,3)==stop);
 // Independently specified 0x0220 messages: no meter or real roast required.
 const uint8_t a[]={253,250,12,0,4,2,32, 0,10, 4,57, 0,9, 0,1, 0,127, 0,75, 250,253};
 const uint8_t b[]={253,250,14,0,5,2,32, 0,88, 0,20, 3,240, 0,3, 0,1, 0,127, 0,60, 250,253};
 for(unsigned split=0;split<=sizeof b;++split){
  rsp::Parser p;std::vector<Reading> got;
  auto add=[&](Reading r){got.push_back(r);};
  p.feed(b,split,add);p.feed(b+split,sizeof b-split,add);
  assert(got.size()==1&&got[0].ag10==1008&&got[0].time10==20&&got[0].rate10==60);
 }
 std::vector<uint8_t> bytes={0,255,253,253,250,1,0,0,2,32,253,250};
 bytes.insert(bytes.end(),a,a+sizeof a);
 bytes.insert(bytes.end(),b,b+sizeof b);
 bytes.insert(bytes.end(),a,a+sizeof a);bytes.back()=0;
 std::vector<Reading> got;rsp::Parser p;
 p.feed(bytes.data(),bytes.size(),[&](Reading r){got.push_back(r);});
 assert(got.size()==2&&got[0].ag10==1081&&got[0].crack==9&&got[0].yellow==1&&got[0].distance==127);
 Capture c;
 c.accept(got[0],1100);c.accept(got[1],1200);
 auto r=c.take(1400,1000);
 assert(r.crack==9&&r.ag10==1008&&!c.take(1500,1000).valid());
 assert(!c.live(3900).valid());
 c.accept(got[0],5000);assert(!c.take(5700,5200).valid());
 // One disabled/missing second must not be filled. The BT and event rows are unchanged.
 std::vector<cubean::LogRow> rows;
 for(unsigned i=0;i<=100;i++){
  rows.push_back({1,i,float(100+i),6,50,60,2,false,i==0?0:i==100?5:-1,i==100});
  if(i&&i!=40)rows.back().meter=i<40?got[0]:r;
 }
 assert(argc>1);
 auto*f=fopen(argv[1],"w");assert(f&&cubean::writeArtisan(f,rows)&&!fclose(f));
 puts("PASS UUID, commands, fragmented/multiple frames, invalid data, freshness, peak, SD export");
}
