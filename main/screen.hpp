#pragma once
#include "link.hpp"
#include <esp_timer.h>
namespace chute {
static Msg latest;
static int64_t seen=0,ping=0,requested=0;
static bool ready=false,confirmed=false;
static Msg pending;static int64_t retryAt=0;
inline int64_t ms(){return esp_timer_get_time()/1000;}
inline void poll(){
 static const bool enabled=paired();if(!enabled)return;
 auto now=ms();
 if(!ready){
   uint8_t c=0;wifi_second_chan_t sec;
   if(esp_wifi_get_channel(&c,&sec)!=ESP_OK||!c)return;
   static bool started=false;
   static int64_t next=0;
   if(now<next)return;
   next=now+1000;
   if(!started)started=begin();
   ready=started&&(esp_now_is_peer_exist(node)||peer(node,true))&&(esp_now_is_peer_exist(all)||peer(all,false));
   if(!ready)return;
 }
 Rx r;
 for(int n=0;n<8&&xQueueReceive(q,&r,0);n++){
   if(!r.broadcast&&!memcmp(r.from,node,6)&&r.m.kind==Status){
     latest=r.m;seen=now;
     if(requested&&latest.left)confirmed=true;
   }
 }
 if(now-seen>500&&now-ping>350){Msg m;m.kind=Discover;send(all,m);ping=now;}
}
inline bool online(){return ready&&seen&&ms()-seen<450;}
// Retry only the original token, and only while the same charge is safe.
inline void serviceLoad(bool allowed,bool start){
 if(!allowed||start)retryAt=0;
 if(!allowed)return;
 if(!start){
  const auto now=ms();
  if(retryAt&&now>=retryAt){
   if(now-retryAt<120&&!confirmed&&online()&&!latest.left&&!latest.error
      &&latest.token==pending.token)send(node,pending);
   retryAt=0;
  }
  return;
 }
 requested=ms();confirmed=false;retryAt=0;
 if(!online()||latest.left||latest.error)return;
 Msg m;m.kind=Load;m.token=latest.token;send(node,m);pending=m;retryAt=requested+100;
}
inline void closeNow(){
 retryAt=0;
 if(!online())return;
 Msg m;m.kind=Close;m.token=latest.token;send(node,m);
}
inline const char* label(){
 static char buf[40];
 if(online()&&latest.error)return "CHARGE\nPWM ERR";
 if(online()&&latest.left){
  snprintf(buf,sizeof buf,"CLOSE\nNOW %us",unsigned((latest.left+999)/1000));return buf;
 }
 if(requested&&ms()-requested<15000&&!confirmed)return "CHECK\nCHUTE";
 if(!online()){
  uint8_t c=0;wifi_second_chan_t sec;
  if(esp_wifi_get_channel(&c,&sec)!=ESP_OK)c=0;
  snprintf(buf,sizeof buf,"CHARGE\nOFF ch%u",unsigned(c));return buf;
 }
 if(confirmed&&ms()-requested<15000&&latest.pulse==1000)return "CHARGE\n1000 us";
 return "CHARGE\nAUTO";
}
}

namespace chute {
inline bool driveDoor(door::Gate &g,uint32_t cmd,uint64_t now){
 door::Packet p;
 if(!g.request(cmd,now,p))return false;
 if(esp_now_send(door::mac,(uint8_t*)&p,sizeof(p))==ESP_OK)return true;
 g.clear();g.missed=true;return false;
}
inline const char *doorLabelText(const door::Gate &g,uint64_t now){
 if(g.missed)return "DOOR\nCHECK!";
 if(!g.online(now))return "DOOR\nOFFLINE";
 if(g.waiting)return "DOOR\nWAIT";
 if(g.confirmed)return "DOOR\nCHECKED";
 if(g.position==door::Lock)return "DOOR\nLOCK CMD";
 if(g.position==door::Release)return "DOOR\nOPEN CMD";
 return "DOOR\nUNKNOWN";
}
inline void serviceDoor(door::Gate &g,uint64_t &releaseAt,uint64_t now){
 g.enabled=true;
 g.tick(now);
 static bool added=false;
 static uint64_t next=0;
 if(ready&&doorQ&&!added&&now>=next){
  next=now+1000;
  esp_now_peer_info_t p{};memcpy(p.peer_addr,door::mac,6);
  p.ifidx=WIFI_IF_STA;p.encrypt=true;
  added=door::loadKey(p.lmk)&&esp_now_add_peer(&p)==ESP_OK;
 }
 if(added){
  door::Packet p;
  if(xQueueReceive(doorQ,&p,0))g.status(p,now);
  if(!g.online(now)&&now>=next){
   next=now+350;door::Packet hello;
   esp_now_send(all,(uint8_t*)&hello,sizeof(hello));
  }
 }
 if(releaseAt){
  if(now<releaseAt||now-releaseAt>250||!driveDoor(g,door::Release,now))g.missed=true;
  releaseAt=0;
 }
}
}
