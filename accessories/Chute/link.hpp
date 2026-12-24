#pragma once
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
namespace chute {
constexpr uint8_t node[]={2,0x67,0x53,177,109,188}, all[]={255,255,255,255,255,255};
// The CI image is inactive until personalized offline.
#if defined(ARDUINO) && __has_include("private_key.inc")
#include "private_key.inc"
#define CUBEAN_CHUTE_PROVISIONED 1
#elif defined(ARDUINO)
// Public build: no AP, radio or servo initialization.
#define CUBEAN_CHUTE_PROVISIONED 0
static uint8_t key[16] = {};
#else
static volatile const uint8_t slot[32]="CUBEAN-LMK-SLOT:UNPAIRED-000000";
static uint8_t key[16];
inline bool paired(){
 for(int i=0;i<16;i++)key[i]=slot[16+i];
 return memcmp(key,"UNPAIRED-000000",16)!=0;
}
#endif
constexpr uint32_t magic=0x43553631;
enum Kind:uint32_t {Discover=1,Status,Load,Close};
struct Msg {uint32_t tag=magic,kind=0,token=0,pulse=0,left=0,error=0;int32_t pa=9999;};
struct Rx {Msg m;uint8_t from[6];bool broadcast;};
static QueueHandle_t q;
inline void receive(const esp_now_recv_info_t* i,const uint8_t* data,int n){
 if(n!=sizeof(Msg)||!q)return;
 Rx r{};memcpy(&r.m,data,n);if(r.m.tag!=magic)return;
 memcpy(r.from,i->src_addr,6);r.broadcast=memcmp(i->des_addr,all,6)==0;
 xQueueSend(q,&r,0);
}
inline bool peer(const uint8_t* mac,bool encrypted){
 esp_now_peer_info_t p{};memcpy(p.peer_addr,mac,6);p.ifidx=WIFI_IF_STA;
 p.encrypt=encrypted;if(encrypted)memcpy(p.lmk,key,16);
 return esp_now_add_peer(&p)==ESP_OK;
}
inline bool begin(){
 q=xQueueCreate(8,sizeof(Rx));
 return q && esp_now_init()==ESP_OK && esp_now_register_recv_cb(receive)==ESP_OK;
}
inline bool send(const uint8_t* mac,const Msg &m){
 return esp_now_send(mac,reinterpret_cast<const uint8_t*>(&m),sizeof(m))==ESP_OK;
}
}
