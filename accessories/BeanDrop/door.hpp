#pragma once
#include <stdint.h>
#include <string.h>
namespace door {
constexpr uint8_t mac[]={2,0x67,0x53,177,109,189};
constexpr uint32_t tag=0x44525031;
enum Action:uint32_t { Hello=10, Report, Lock, Release };
struct Packet {
 uint32_t magic=tag, kind=Hello, ticket=0, ack=0, position=0, fault=0, reserved=0;
};
static_assert(sizeof(Packet)==28,"wire layout");
static volatile const uint8_t slot[32]="BEAN-DROP-LMK01:UNPAIRED-000000";
inline bool loadKey(uint8_t *out){
 for(int i=0;i<16;i++)out[i]=slot[16+i];
 return memcmp(out,"UNPAIRED-000000",16)!=0;
}
struct Gate {
 bool enabled=false,confirmed=false,missed=false;
 uint32_t position=0,waiting=0,target=0,ticket=0;
 uint64_t seen=0,sent=0;
 bool online(uint64_t now)const{return ticket&&now>=seen&&now-seen<450;}
 bool canCharge(uint64_t now)const{
  return !enabled||(online(now)&&confirmed&&!waiting&&position==Lock);
 }
 void clear(){confirmed=false;position=0;ticket=0;waiting=0;}
 void tick(uint64_t now){
  if((waiting&&now-sent>=1300)||(ticket&&!online(now))){
   if(waiting)missed=true;
   clear();
  }
 }
 bool request(uint32_t action,uint64_t now,Packet &out){
  if(!online(now)||waiting||(action!=Lock&&action!=Release))return false;
  confirmed=false;missed=false;waiting=ticket;target=action;sent=now;
  out.kind=action;out.ticket=ticket;return true;
 }
 void status(Packet p,uint64_t now){
  tick(now);
  if(p.magic!=tag||p.kind!=Report)return;
  if(p.fault||!p.ticket){missed=true;clear();return;}
  seen=now;ticket=p.ticket;
  if(p.position!=Lock)confirmed=false;
  if(waiting&&p.ack==waiting&&p.position==target)waiting=0;
  position=p.position;
 }
};
inline bool valid(const Packet &p,uint32_t token,uint32_t age){
 return p.magic==tag&&(p.kind==Lock||p.kind==Release)&&token&&p.ticket==token&&age<700;
}
}
