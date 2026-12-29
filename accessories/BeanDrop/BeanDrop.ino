#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_mac.h>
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
struct Config{uint16_t unlock,lock,travel,channel,center;};
Config cfg={500,1500,500,11,1500};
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
 return c.center>=500&&c.center<=2500&&c.unlock>=500&&c.unlock<=2500&&c.lock>=500&&c.lock<=2500&&
 abs(int(c.lock)-int(c.unlock))>=100&&c.travel>=300&&c.travel<=950&&c.channel>=1&&c.channel<=11;
}
bool bench=false;
uint32_t pulse=0,goal=0,origin=0,rampStart=0,lastWeb=0;
char nonce[17];
bool outputPulse(uint32_t us){
 if(us<500||us>2500)return false;
 if(!attached)attached=ledcAttach(5,50,14);
 if(!attached||!ledcWrite(5,(us*16384UL+10000)/20000)){failed=true;return false;}
 pulse=us;return true;
}
void ramp(uint32_t us){
 origin=pulse;goal=us;rampStart=millis();
 if(!origin||origin==goal){outputPulse(us);goal=0;}
}
void advance(){
 if(!goal||failed)return;
 uint32_t dt=millis()-rampStart;
 if(dt>=cfg.travel){outputPulse(goal);goal=0;return;}
 outputPulse(int(origin)+(int(goal)-int(origin))*int(dt)/cfg.travel);
}
void off(){
 if(attached)ledcDetach(5);
 pinMode(5,INPUT);attached=false;pulse=goal=0;
}
uint16_t numberArg(const char *name){
 String s=web.arg(name);
 if(!s.length()||s.length()>4)return 0;
 for(unsigned i=0;i<s.length();i++)if(!isDigit(s[i]))return 0;
 return uint16_t(s.toInt());
}
void field(String &s,const char *name,int v,int lo=500,int hi=2500){
 s+="<label>"+String(name)+"<input type=number required name="+name+" min="+String(lo)+" max="+String(hi)+" value="+String(v)+"></label>";
}
void page(){
 String s=F("<meta name=viewport content='width=device-width,initial-scale=1'><style>body{background:#101920;color:#f6faf9;font:17px system-ui;margin:1.4em auto;padding:12px;max-width:480px}input,button{border:0;border-radius:9px;margin:6px 1px;padding:12px;font:inherit}input{display:block;width:85%}button{background:#80dfcf}h3{color:#80dfcf}.off{background:#ffc095}label{display:inline-block;width:49%}</style><h3>CUBEAN / GPIO5</h3><h2>Bean Drop</h2>");
 s+=bench?"BENCH TEST / radio disabled":linked?"Screen discovered":"Listening";
 s+="<p>Channel "+String(WiFi.channel())+" / discoveries "+String(discoveries)+" / TX errors "+String(errors);
 s+="<p>Output: ";s+=failed?String("PWM fault"):pulse?String(pulse)+" us":String("off");
 s+=" / no position sensor <a style='color:white' href='/'>Refresh</a>";
 if(linked)s+="<p>For bench tests turn off the cold S31 and restart this S3 with the horn removed.";
 else{
  s+="<form method=post action=/bench><input type=hidden name=nonce value="+String(nonce)+">";
  if(!bench)s+=F("<p>Cold, empty machine only. Remove the horn and support the door. Radio stays disabled until restart.</p><button name=action value=enter>Enter isolated test mode</button>");
  else{
   s+=F("<p>Clear the shaft. First pulse moves directly. Output stops after 30 seconds of inactivity.</p><button class=off name=action value=off formnovalidate>Signal off</button><h3>Test servo</h3>");
   field(s,"pulse",pulse?pulse:cfg.center);
   s+=F("<button name=action value=go>Apply pulse</button><p><button name=action value=m50>-50</button><button name=action value=m10>-10</button><button name=action value=p10>+10</button><button name=action value=p50>+50</button><h3>Calibration</h3>");
   field(s,"unlock_us",cfg.unlock);field(s,"center_us",cfg.center);field(s,"lock_us",cfg.lock);field(s,"travel_ms",cfg.travel,300,950);field(s,"channel",cfg.channel,1,11);
   s+=F("<p><button name=action value=open>Unlock</button><button name=action value=center>Center</button><button name=action value=lock>Lock</button><p>Preset buttons use entered values. Save never moves the servo. Reboot for radio mode.</p><button name=action value=save>Save settings</button>");
  }
  s+="</form>";
 }
 web.sendHeader("Cache-Control","no-store");web.send(200,"text/html",s);
}
void testPost(){
 if(linked||web.arg("nonce")!=nonce){web.send(403,"text/plain","Reload. Bench only before pairing.");return;}
 String a=web.arg("action");
 if(a=="enter"&&!bench){bench=true;}
 else if(!bench){web.send(409,"text/plain","Enter test mode first");return;}
 else if(a=="off")off();
 else{
  Config c={numberArg("unlock_us"),numberArg("lock_us"),numberArg("travel_ms"),numberArg("channel"),numberArg("center_us")};
  if(!sane(c)){web.send(400,"text/plain","Check limits and separate lock and unlock by at least 100 us.");return;}
  if(a=="save"){
   if(goal||prefs.putBytes("cfg",&c,sizeof(c))!=sizeof(c)){web.send(409,"text/plain","Wait for movement or check storage");return;}
   cfg=c;
  }else{
   int v=numberArg("pulse");
   if(a=="center")v=c.center;
   else if(a=="open")v=c.unlock;
   else if(a=="lock")v=c.lock;
   else if(a=="m50")v-=50;
   else if(a=="m10")v-=10;
   else if(a=="p10")v+=10;
   else if(a=="p50")v+=50;
   else if(a!="go")v=0;
   if(v<500||v>2500||goal||failed){web.send(409,"text/plain","Busy, PWM fault or pulse outside 500-2500 us");return;}
   cfg=c;ramp(v);lastWeb=millis();
  }
 }
 snprintf(nonce,sizeof(nonce),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
 web.sendHeader("Location","/");web.send(303,"text/plain","");
}
void setup(){
 pinMode(5,INPUT);
 if(!loadKey(lmk))return;
 for(int i=0;i<16;i++)password[i]=passwordSlot[i+16];
 if(!strcmp(password,"UNPAIRED-000000"))return;
 if(!prefs.begin("beandrop",false))return;
 if(prefs.isKey("cfg")&&(prefs.getBytes("cfg",&cfg,sizeof(cfg))!=sizeof(cfg)||!sane(cfg)))return;
 inbox=xQueueCreate(8,sizeof(Frame));
 if(!inbox||esp_iface_mac_addr_set(mac,ESP_MAC_WIFI_STA)!=ESP_OK||!WiFi.mode(WIFI_AP_STA)||
 !WiFi.softAP("CubeanDrop",password,cfg.channel,0,1)||esp_now_init()!=ESP_OK||
 esp_now_register_recv_cb(receiveDoor)!=ESP_OK){inbox=nullptr;return;}
 uint8_t actual[6];
 if(esp_wifi_get_mac(WIFI_IF_STA,actual)!=ESP_OK||memcmp(actual,mac,6)){inbox=nullptr;return;}
 WiFi.setSleep(false);
 web.on("/",HTTP_GET,page);
 snprintf(nonce,sizeof(nonce),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
 web.on("/bench",HTTP_POST,testPost);
 web.begin();
}
void loop(){
 if(!inbox){delay(100);return;}
 advance();
 if(bench&&attached&&millis()-lastWeb>30000)off();
 if(!moving&&!goal)web.handleClient();
 if(bench){delay(2);return;}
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
  uint32_t us=f.p.kind==Lock?cfg.lock:cfg.unlock;
  ramp(us);if(failed)continue;
  moving=f.p.kind;position=0;startMove=millis();
 }
 uint32_t now=millis();
 if(moving&&!goal&&!failed&&now-startMove>=cfg.travel){position=moving;moving=0;}
 if(now-issued>=600)renew();
 if(linked&&now-lastStatus>=90){
  lastStatus=now;Packet p;p.kind=Report;p.ticket=token;p.position=position;p.ack=ack;p.fault=failed;
  if(esp_now_send(remoteMac,(uint8_t*)&p,sizeof(p))!=ESP_OK)errors++;
 }
 delay(2);
}
