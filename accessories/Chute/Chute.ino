// ESP32-S3 / Arduino-ESP32 3.x. USB powers board. Separate regulated
// 5 V powers servo. Join grounds. GPIO5 to servo signal only.
#include <WiFi.h>
#include <Preferences.h>
Preferences prefs;


#include <WebServer.h>
WebServer server(80);
constexpr int signalPin = 5;
const char page[] = R"HTML(
<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Servo tester</title>
<style>
body{background:#101820;color:white;font:18px system-ui;max-width:420px;margin:3vh auto;padding:20px}
small{color:#7fe5cb;letter-spacing:2px}h1{margin:8px 0}input,button{width:100%;accent-color:#7fe5cb;height:54px}
button{border:none;border-radius:12px;background:#7fe5cb;color:#101820;font:bold 17px system-ui}
div{display:flex;gap:10px;margin:12px 0}#off{background:#ffb39e}p{color:#bed0da}
button:disabled{opacity:.45}p{font-size:15px}button{height:48px} .save{background:#344455;color:white}</style>
<small>ESP32-S3 / 50 Hz / Charge 1</small><section style="background:#203140;padding:14px;border-radius:14px;margin:12px 0">
<small>MPXV7002DP · P1 − P2</small>
<h1 id="pa">Connecting…</h1>
<p id="units"></p><p id="info"></p>
<button id="zero" disabled>Zero pressure</button>
<p id="note">Equalize both ports before zeroing.</p></section>
<main><h2>Top chute</h2>
<p id="state"></p><button onclick="fetch('/close',{method:'POST'})">Close now</button>
<p>Touchscreen or remote CHARGE opens for 5 seconds. Check the chute visually.</p>
<form action="/channel" method="post">Match S31 Wi-Fi channel (1–11)
<input name="ch" type="number" min="1" max="11" required><button>Save channel</button></form>
</main><script>
setInterval(async()=>{try{document.getElementById('state').textContent=await (await fetch('/state',{cache:'no-store'})).text()}catch{document.getElementById('state').textContent='Offline'}},500)
</script>
<script>
const el=id=>document.getElementById(id);
let timer;
async function pressure(z=false){
 clearTimeout(timer);
 el('zero').disabled=true;
 try{
 const r=await fetch(z?'/zero':'/pressure',{method:z?'POST':'GET',cache:'no-store',signal:AbortSignal.timeout(1800)});
 if(!r.ok)throw Error();
 const [mv,p,ok,tared,canZero]=await r.json();
 el('pa').textContent=ok?Math.round(p)+' Pa':'— Pa';
 el('units').textContent=ok?(p/1000).toFixed(3)+' kPa  ·  '+(p/249.089).toFixed(3)+' inH₂O':'Check sensor wiring or pressure range';
 el('info').textContent='GPIO4 · '+mv+' mV  /  '+(tared?'Zeroed':'Nominal zero');
 el('zero').disabled=!canZero;
 el('note').textContent=canZero?'Equalize both ports before zeroing.':'Equalize both ports and wait for a stable reading.';
 }catch(e){
 el('pa').textContent='Offline';el('units').textContent='';el('info').textContent='';el('note').textContent='Reading unavailable. Retrying…';
 }
 timer=setTimeout(()=>pressure(),500);
}
el('zero').onclick=()=>{if(confirm('Both ports at equal pressure?'))pressure(true)};
pressure();
</script>
)HTML";
// MPXV7002DP on regulated 5 V. OUT to GPIO4 via 33k, GPIO4 to ground via 33k and 100 nF.
constexpr int adcPin=4;
float zeroMv=1250, adcMv=0;
bool tared=false,stable=false;
uint32_t lastSample=0,lastBlock=0;
void samplePressure(){
 static int count=0,lo=4000,hi=0,sum=0;
 uint32_t now=millis();
 if(now-lastSample<5)return;
 lastSample=now;
 int mv=analogReadMilliVolts(adcPin);
 sum+=mv;
 if(mv<lo)lo=mv;
 if(mv>hi)hi=mv;
 if(++count==64){
   adcMv=sum/64.0f;
   stable=hi-lo<40;
   lastBlock=now;
   sum=count=hi=0;lo=4000;
 }
}
void pressureReply(bool resetZero){
 bool fresh=lastBlock && millis()-lastBlock<1000;
 bool canZero=fresh && stable && adcMv>=1050 && adcMv<=1450;
 if(resetZero){
   if(!canZero){server.send(409,"text/plain","Equalize ports");return;}
   zeroMv=adcMv;tared=true;
 }
 float pa=2.0f*(adcMv-zeroMv);
 bool valid=fresh && adcMv>80 && adcMv<2500 && fabsf(pa)<=2000;
 char buf[96];
 snprintf(buf,sizeof(buf),"[%.1f,%.1f,%d,%d,%d]",adcMv,pa,valid,tared,canZero);
 server.sendHeader("Cache-Control","no-store");
 server.send(200,"application/json",buf);
}
#include <esp_mac.h>
#include "cycle.hpp"
#include "link.hpp"
ChuteCycle cycle;
volatile int reportPa=9999;
uint8_t ch=1;
bool drive(int us){return ledcWrite(signalPin,(us*16384L+10000)/20000);}
QueueHandle_t closeQ;
volatile uint32_t shown=0;
volatile bool busy=false;
void servoTask(void*){
 using namespace chute;
 uint8_t remote[6]={};bool known=false;
 uint32_t token=esp_random()|1u,issued=millis(),last=0,previous=0;
 for(;;){
   uint32_t now=millis();
   cycle.tick(now,drive);
   int request;
   if(xQueueReceive(closeQ,&request,0)){cycle.close(now,drive);previous=0;token=esp_random()|1u;issued=now;}
   if(now-issued>=1500){previous=token;token=esp_random()|1u;issued=now;}
   Rx r;
   if(xQueueReceive(q,&r,0)){
     if(r.broadcast&&r.m.kind==Discover&&!known){
       memcpy(remote,r.from,6);known=peer(remote,true);
     }else if(known&&!r.broadcast&&!memcmp(remote,r.from,6)&&(r.m.token==token||(previous&&r.m.token==previous&&now-issued<500))){
       if(r.m.kind==Load||r.m.kind==Close){
         previous=0;token=esp_random()|1u;issued=now;
         if(r.m.kind==Load)cycle.load(now,drive);else cycle.close(now,drive);
       }
     }
   }
   shown=cycle.fault?9999:cycle.output;busy=cycle.active;
   if(known&&now-last>=100){
     Msg m;m.kind=Status;m.pulse=cycle.output;m.left=cycle.remaining(now);
     m.error=cycle.fault;m.token=token;
     m.pa=reportPa;send(remote,m);last=now;
   }
   vTaskDelay(1);
 }
}
void setup() {
#if CUBEAN_CHUTE_PROVISIONED
  analogReadResolution(12);
  analogSetPinAttenuation(adcPin,ADC_11db);
  server.on("/pressure",HTTP_GET,[](){pressureReply(false);});
  server.on("/zero",HTTP_POST,[](){pressureReply(true);});
  pinMode(signalPin, OUTPUT);
  digitalWrite(signalPin, LOW);
  if (!ledcAttach(signalPin,50,14) || !ledcWrite(signalPin,0)) return;
  if(!prefs.begin("chute1",false))return;
  ch=prefs.getUChar("channel",1);
  if(esp_iface_mac_addr_set(chute::node,ESP_MAC_WIFI_STA)!=ESP_OK)return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  if(!WiFi.softAP("CubeanChute",CHUTE_AP_PASSWORD,ch,0,1))return;
  closeQ=xQueueCreate(1,sizeof(int));
  if(!closeQ||!chute::begin()||xTaskCreate(servoTask,"chute",4096,nullptr,4,nullptr)!=pdPASS)return;
  server.on("/",HTTP_GET,[](){server.send(200,"text/html",page);});
  server.on("/state",HTTP_GET,[](){server.send(200,"text/plain",String("Channel ")+ch+" / "+(shown==9999?"PWM error":shown==500?"500 us":shown==1000?"1000 us":"Signal off"));});
  server.on("/close",HTTP_POST,[](){int v=1;xQueueOverwrite(closeQ,&v);server.send(202,"text/plain","Queued");});
  server.on("/channel",HTTP_POST,[](){
    int n=server.arg("ch").toInt();
    if(n<1||n>11||busy||shown!=0){server.send(409,"text/plain","Set before first use after power-up");return;}
    if(!prefs.putUChar("channel",n)){server.send(500,"text/plain","Write failed");return;}
    server.send(200,"text/plain","Saved. Restart manually when idle.");
  });
  server.begin();
#else
  pinMode(signalPin, INPUT);
#endif
}
void loop(){
#if CUBEAN_CHUTE_PROVISIONED
 samplePressure();
 float pa=2*(adcMv-zeroMv);
 reportPa=lastBlock&&millis()-lastBlock<1000&&adcMv>80&&adcMv<2500&&fabsf(pa)<=2000?lroundf(pa):9999;
 server.handleClient();delay(2);
#else
 delay(1000);
#endif
}
