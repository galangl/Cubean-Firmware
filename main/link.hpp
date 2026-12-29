#pragma once
#include "door.hpp"
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <cstring>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#ifndef ARDUINO
#include "obs_pair.hpp"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include <cstdlib>
#endif
namespace chute {
constexpr uint8_t node[]={2,0x67,0x53,177,109,188}, all[]={255,255,255,255,255,255};
// S31 can retain its own existing pairing from the verified prior image.
#ifdef ARDUINO
#include "private_key.inc"
#else
static volatile const uint8_t slot[32]="CUBEAN-LMK-SLOT:UNPAIRED-000000";
static uint8_t key[16];
inline void restorePreviousPairing(){
 // Read only this board's other slot before the UI starts. Never transmit or log key material.
 const auto *prev = esp_ota_get_next_update_partition(nullptr);
 esp_app_desc_t desc{};
 if(!prev || prev==esp_ota_get_running_partition() ||
    esp_ota_get_partition_description(prev,&desc)!=ESP_OK ||
    strncmp(desc.project_name,"cubean_viewe_full",sizeof desc.project_name)) return;
 if(strncmp(desc.version,"0.11.18-stune7-viewe-full",sizeof desc.version) &&
    strncmp(desc.version,"0.11.19-stune8-viewe-full",sizeof desc.version) &&
    strncmp(desc.version,"0.11.20-stune9-viewe-full",sizeof desc.version)) return;
 const esp_partition_pos_t pos{prev->address,prev->size};
 esp_image_metadata_t meta{};
 if(esp_image_verify(ESP_IMAGE_VERIFY_SILENT,&pos,&meta)!=ESP_OK ||
    !meta.image_len || meta.image_len>prev->size) return;
 auto *buf=static_cast<uint8_t *>(malloc(4127));
 if(!buf) return;
 obs_pair::recover([prev](size_t off,uint8_t *p,size_t n){
    return esp_partition_read(prev,off,p,n)==ESP_OK;
 },meta.image_len,buf,key);
 memset(buf,0,4127);
 free(buf);
}
inline bool paired(){
 if(std::any_of(key,key+16,[](uint8_t b){ return b!=0; }) &&
    memcmp(key,"UNPAIRED-000000",16)!=0) return true;
 for(int i=0;i<16;i++)key[i]=slot[16+i];
 return memcmp(key,"UNPAIRED-000000",16)!=0;
}
#endif
constexpr uint32_t magic=0x43553631;
enum Kind:uint32_t {Discover=1,Status,Load,Close};
struct Msg {uint32_t tag=magic,kind=0,token=0,pulse=0,left=0,error=0;int32_t pa=9999;};
struct Rx {Msg m;uint8_t from[6];bool broadcast;};
static QueueHandle_t q,doorQ;
inline void receive(const esp_now_recv_info_t* i,const uint8_t* data,int n){
 if(n==sizeof(door::Packet)&&doorQ&&!memcmp(i->src_addr,door::mac,6)&&i->des_addr[0]!=255){
  door::Packet p;memcpy(&p,data,sizeof(p));
  if(p.magic==door::tag&&p.kind==door::Report)xQueueOverwrite(doorQ,&p);
  return;
 }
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
 if(!q)q=xQueueCreate(8,sizeof(Rx));
 if(!doorQ)doorQ=xQueueCreate(1,sizeof(door::Packet));
 return q && esp_now_init()==ESP_OK && esp_now_register_recv_cb(receive)==ESP_OK;
}
inline bool send(const uint8_t* mac,const Msg &m){
 return esp_now_send(mac,reinterpret_cast<const uint8_t*>(&m),sizeof(m))==ESP_OK;
}
}
