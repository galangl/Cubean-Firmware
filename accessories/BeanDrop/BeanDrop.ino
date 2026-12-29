#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "door.hpp"
using namespace door;
WebServer web(80);
Preferences prefs;
struct Frame{Packet p;uint8_t from[6];bool broadcast;};
QueueHandle_t inbox;
uint8_t remoteMac[6],lmk[16];
bool linked=false,attached=false,failed=false;
uint32_t issued=0,token=0,lastStatus=0,ack=0,position=0,startMove=0,moving=0;
uint32_t discoveries=0,errors=0;
struct Config{uint16_t unlock,lock,travel,channel;};
Config cfg={500,1500,500,11};
static volatile const char passwordSlot[32]="BEAN-DROP-AP001:UNPAIRED-000000";
char password[17]={};
void receiveDoor(const esp_now_recv_info_t *i,const uint8_t *data,int n){
 if(n!=sizeof(Packet))return;
 Frame f{};memcpy(&f.p,data,n);
 if(f.p.magic!=tag)return;
 memcpy(f.from,i->src_addr,6);f.broadcast=i->des_addr[0]==255;
 xQueueSend(inbox,&f,0);
}
void renew(){
 do{token=esp_random();}while(!token||token==ack);
 issued=millis();
}
bool sane(Config c){
 return c.unlock>=500&&c.unlock<=2500&&c.lock>=500&&c.lock<=2500&&
 abs(int(c.lock)-int(c.unlock))>=100&&c.travel>=300&&c.travel<=950&&c.channel>=1&&c.channel<=11;
}
void page(){
 String s=F("<meta name=viewport content='width=device-width,initial-scale=1'><style>body{background:#101920;color:white;font:18px system-ui;margin:2em auto;max-width:420px}input,button{display:block;margin:8px 0;padding:10px;font:inherit}button{background:#80dfcf}</style><h2>Bean Drop / GPIO5</h2>");
 s+=linked?"Screen discovered":"Listening";
 s+=" / channel "+String(WiFi.channel())+" / discoveries "+String(discoveries)+" / send errors "+String(errors);
 s+="<p>Last output: ";s+=failed?"PWM fault":moving?"moving":position==Lock?"lock pulse":position==Release?"unlock pulse":"off";
 s+=F("</p>No position sensor. Test unloaded using the S31 door controls. Settings available before first movement.<form method=post action=/save>");
 auto field=[&](const char *name,int v){s+="<p>"+String(name)+"<input required type=number name="+name+" value="+String(v)+"></p>";};
 field("unlock_us",cfg.unlock);field("lock_us",cfg.lock);field("travel_ms",cfg.travel);field("channel",cfg.channel);
 s+="<button>Save for next boot</button></form>";
 web.send(200,"text/html",s);
}
void setup(){
 pinMode(5,INPUT);
 if(!loadKey(lmk))return;
 for(int i=0;i<16;i++)password[i]=passwordSlot[i+16];
 if(!strcmp(password,"UNPAIRED-000000"))return;
 if(!prefs.begin("beandrop",false))return;
 if(prefs.isKey("cfg")&&(prefs.getBytes("cfg",&cfg,sizeof(cfg))!=sizeof(cfg)||!sane(cfg)))return;
 inbox=xQueueCreate(8,sizeof(Frame));
 if(!inbox||!WiFi.mode(WIFI_AP_STA)||esp_wifi_set_mac(WIFI_IF_STA,mac)!=ESP_OK||
 !WiFi.softAP("CubeanDrop",password,cfg.channel,0,1)||esp_now_init()!=ESP_OK||
 esp_now_register_recv_cb(receiveDoor)!=ESP_OK){inbox=nullptr;return;}
 WiFi.setSleep(false);
 web.on("/",HTTP_GET,page);
 web.on("/save",HTTP_POST,[](){
  auto number=[](String s)->uint16_t{
   if(!s.length()||s.length()>4)return 0;
   for(unsigned i=0;i<s.length();i++)if(!isDigit(s[i]))return 0;
   return uint16_t(s.toInt());
  };
  Config c={number(web.arg("unlock_us")),number(web.arg("lock_us")),number(web.arg("travel_ms")),number(web.arg("channel"))};
  if(attached||!sane(c)){web.send(409,"text/plain","Check range or restart before movement");return;}
  if(prefs.putBytes("cfg",&c,sizeof(c))!=sizeof(c)){web.send(500,"text/plain","Write failed");return;}
  web.send(200,"text/plain","Saved. Restart S3 to apply.");
 });
 web.begin();
}
void loop(){
 if(!inbox){delay(100);return;}
 web.handleClient();
 Frame f;
 for(int n=0;n<8&&xQueueReceive(inbox,&f,0);n++){
  if(f.broadcast&&f.p.kind==Hello){
   discoveries++;
   if(!linked){
    esp_now_peer_info_t p{};p.ifidx=WIFI_IF_STA;p.encrypt=true;
    memcpy(p.peer_addr,f.from,6);memcpy(p.lmk,lmk,16);
    if(esp_now_add_peer(&p)==ESP_OK){memcpy(remoteMac,f.from,6);linked=true;renew();}
   }
   continue;
  }
  if(!linked||f.broadcast||memcmp(remoteMac,f.from,6)||moving||failed||
     !valid(f.p,token,millis()-issued))continue;
  ack=token;renew();
  if(!attached)attached=ledcAttach(5,50,14);
  uint32_t us=f.p.kind==Lock?cfg.lock:cfg.unlock;
  if(!attached||!ledcWrite(5,(us*16384UL+10000)/20000)){failed=true;continue;}
  moving=f.p.kind;position=0;startMove=millis();
 }
 uint32_t now=millis();
 if(moving&&now-startMove>=cfg.travel){position=moving;moving=0;}
 if(now-issued>=600)renew();
 if(linked&&now-lastStatus>=90){
  lastStatus=now;Packet p;p.kind=Report;p.ticket=token;p.position=position;p.ack=ack;p.fault=failed;
  if(esp_now_send(remoteMac,(uint8_t*)&p,sizeof(p))!=ESP_OK)errors++;
 }
 delay(2);
}
