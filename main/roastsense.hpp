#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <array>

namespace rsp {
// COFFLOL RoastSense Pro. UUIDs below use the ESP-IDF little-endian convention.
inline constexpr uint8_t service[16]={0x2d,0x71,0xa2,0x59,0xb4,0x58,0xc8,0x12,0x99,0x99,0x43,0x95,0x12,0x2f,0x46,0x59};
inline constexpr uint8_t io[16]={0,0,0,0,0x11,0x11,0x11,0x11,0x22,0x22,0x22,0x22,0x33,0x33,0x33,0x33};
enum class Command { Curve, Start, Stop };
inline std::array<uint8_t,10> request(Command op,uint8_t seq) {
 return {0xfd,0xfa,1,0x80,seq,2,uint8_t(op==Command::Curve?0x10:0x11),
         uint8_t(op==Command::Curve?0x10:op==Command::Start?1:2),0xfa,0xfd};
}
inline bool advertised(const uint8_t* b,size_t size){
 for(size_t offset=0;offset<size;){
  size_t n=b[offset++];
  if(!n||n>size-offset)break;
  auto kind=b[offset];auto* v=b+offset+1;offset+=n;--n;
  if(kind==6||kind==7||kind==0x21){
   for(size_t j=0;j+16<=n;j+=16)if(!memcmp(v+j,service,16))return true;
  }
  if(kind==8||kind==9){
   for(auto name:{"roastsense","cofflol","rsp"}){
    size_t i=0;
    while(i<n&&name[i]&&((v[i]|32)==name[i]))++i;
    if(!name[i])return true;
   }
  }
 }
 return false;
}
struct Reading {
 uint16_t ag10=0xffff,crack=0,yellow=0,distance=0,rate10=0,time10=0;
 bool valid()const{return ag10<=2000;}
 // On both transports the auxiliary array is indexed by Cubean elapsed seconds.
 void print(FILE*f,uint32_t sec)const{
  fprintf(f,"[%u,%.1f,%u,%u,%u,%.1f,%.1f]",unsigned(sec),ag10/10.,unsigned(crack),
          unsigned(yellow),unsigned(distance),rate10/10.,time10/10.);
 }
};
inline uint16_t be(const uint8_t*p){return uint16_t(p[0])<<8|p[1];}
// Scan for complete measurement frames only. A truncated message or stray
// FD FA must not make us wait for a bogus 255-byte payload.
struct Parser {
 uint8_t b[23]{};size_t n=0;
 void remove(size_t k){n-=k;memmove(b,b+k,n);}
 template<class Emit> void feed(const uint8_t* p,size_t len,Emit emit){
  for(size_t i=0;i<len;++i){
   b[n++]=p[i];
   while(n){
    if(b[0]!=0xfd||(n>1&&b[1]!=0xfa)){remove(1);continue;}
    if(n<3)break;
    if((b[2]!=12&&b[2]!=14)||(n>=7&&be(b+5)!=0x220)){remove(1);continue;}
    size_t size=9+b[2];
    if(n<size)break;
    if(be(b+size-2)!=0xfafd){remove(1);continue;}
    if(be(b+5)==0x220){
     auto*q=b+size-14;
     Reading r{be(q+2),be(q+4),be(q+6),be(q+8),be(q+10),be(q)};
     if(r.valid())emit(r);
    }
    remove(size);
   }
  }
 }
};
struct Capture {
 Reading last{};
 uint64_t received=0;
 uint16_t peak=0;
 bool pending=false;
 void accept(Reading r,uint64_t now){
  if(!last.valid()||now-received>2500)peak=0;
  peak=std::max(peak,r.crack);last=r;received=now;pending=true;
 }
 Reading live(uint64_t now)const{return now>=received&&now-received<=2500?last:Reading{};}
 Reading take(uint64_t now,uint64_t start){
  auto r=pending&&received>=start?live(now):Reading{};
  if(r.valid())r.crack=peak;
  pending=false;peak=0;return r;
 }
};
enum class Action { Find, Next, Link, Test, End, Disconnect };
struct View {
 const char* state="off";const char* message="Meter off";
 Reading reading{};char device[24]{};int choices=0;
 bool canFind=false,canLink=false,canTest=false,testing=false,canDisconnect=false;
 bool remembered=false,reconnecting=false,savePending=false;
 unsigned retrySeconds=0;
};
View view(uint64_t now);
void action(Action a);
void running(bool on);
void allowPairing(bool allowed);
void restoreMeter();
void saveMeterIfChanged();
Reading sample(uint64_t now,uint64_t start);
extern Reading* history;
}
