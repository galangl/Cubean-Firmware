#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "door.hpp"
#include "controllers.hpp"
#include "assist.hpp"
#include "decoder_log.hpp"
namespace cubean {
enum class Source { Local, Ble, Serial, Web, ArtisanWS };
inline const char* sourceName(Source s){const char* names[]={"Standalone","HiBean BLE","Artisan USB","Standalone Web","Artisan Wi-Fi"};return names[int(s)];}
enum Event { Charge, Dry, FCs, FCe, SCs, Drop, EventCount };
inline constexpr const char *eventNames[] = {"Charge","Dry end","FC start","FC end","SC start","Drop"};
inline constexpr char DecoderId[]="cubean-corrected-v1";
struct Sample { uint32_t sec; float temp, ror; uint8_t heat,fan; uint8_t drum=0; bool cooling=false; };
struct Parser {
 std::array<uint8_t,11> b{}; size_t n=0; uint32_t bytes=0,badChecksums=0;
 std::array<uint8_t,32> recent{};size_t recentCount=0;
 std::array<uint8_t,11> lastBad{};uint8_t expectedSum=0;
 template<class F> void feed(uint8_t v,F emit) {
  ++bytes; if(recentCount<recent.size())recent[recentCount++]=v;else {std::memmove(recent.data(),recent.data()+1,recent.size()-1);recent.back()=v;} b[n++]=v;
  while(n && b[0]!=0xfe)std::memmove(b.data(),b.data()+1,--n);
  if(n>1&&b[1]!=0xef){std::memmove(b.data(),b.data()+1,--n);if(b[0]!=0xfe)n=0;}
  if(n!=11)return;
  uint8_t sum=0;for(int i=0;i<10;i++)sum+=b[i];
  if(sum==b[10]){emit(b.data());n=0;}
  else {++badChecksums;lastBad=b;expectedSum=sum;std::memmove(b.data(),b.data()+1,10);n=10;
   while(n&&(b[0]!=0xfe||(n>1&&b[1]!=0xef)))std::memmove(b.data(),b.data()+1,--n);
  }
 }
};
struct Decoder {
 bool high=false;
 float prev=NAN; bool fam=false,pendingFam=false; uint8_t pendingCnt=0;
 uint64_t lastSwitchMs=0,lastMs=0;

 // fam is debounced. usedHigh is the actual curve evaluated for this frame,
 // including the first credible response to a changed range request.
 bool usedHigh=false,guarded=false,haveTime=false;
 float rate=0,transfer=0,transferStart=0,transferLeft=0,applied=0;
 uint64_t transferAt=0,requestAt=0,lastGuard=0;
 float priorCurve=NAN;
 bool allowTransient=false;
 void clearTransfer(){
   transfer=transferLeft=applied=0;
 }
 void clearTracking(){
   clearTransfer();rate=0;pendingCnt=0;allowTransient=false;usedHigh=fam;priorCurve=NAN;
 }
 float atom(uint16_t raw,int panel,uint64_t now,bool chargeWindow){
  // Never turn invalid ADC samples into a synthetic or held temperature.
  guarded=false;applied=0;
  if(raw==0||raw>=4095){clearTracking();return NAN;}
  if(panel>=0){
   clearTracking();
   float x=std::log(float(raw)/(4095-raw));int f=panel&0xf0;
   float lo=74.49f-24.65f*x-.24f*x*x*x;
   if(f==0||f==0x20||f==0x60)return lo;
   if(f==0x30||f==0x70)return -66.198f*std::asin(std::clamp(.00063224f*raw-1.4507f,-1.f,1.f))+162.93f;
   float hi=171.917f-38.975f*x+.536f*x*x*x;
   return std::fabs(lo-80)<std::fabs(hi-80)?lo:hi;
  }
   // Curves
   const float x  = std::log(float(raw)/(4095-raw));
   const float yL = 74.49f - 24.65f*x - .24f*x*x*x;
   const float yH = -66.198f*std::asin(std::clamp(.00063224f*raw-1.4507f,-1.f,1.f))+162.93f;
 

   // First sample -> start LOW
   if (std::isnan(prev)) {
     fam=false;usedHigh=false;
     prev=yL;priorCurve=yL;lastMs=now;haveTime=true;
     return prev;
   }
 
   // ---- Decide which family we "prefer" this sample ----
   constexpr float MARGIN = 2.0f;          // °C extra hysteresis
   bool prefer = fam;
 
   if (prev <= (78.f - MARGIN))        prefer = false;
   else if (prev >= (80.f + MARGIN))  prefer = true;
   else {
     // In the boundary band: choose the curve that causes the smaller jump
     const float dL = fabsf(yL - prev);
     const float dH = fabsf(yH - prev);
     prefer = (dH < dL) ? true : false;
   }
 
   const uint64_t elapsed=now>=lastMs?now-lastMs:0;
   const bool fresh=haveTime && now>=lastMs && elapsed<=1500;
   if(!fresh)clearTracking();
   const float dt=float(elapsed)*.001f;
   const bool inBand=fresh && prev>=75.f && prev<=83.f;
   const bool priorFamily=fam;
   const bool priorUsed=usedHigh;
   const bool cooldownOver=now>=lastSwitchMs && now-lastSwitchMs>=1500;
   if(prefer!=fam){
     if(pendingFam!=prefer){pendingFam=prefer;pendingCnt=1;}
     else if(pendingCnt<2)++pendingCnt;
     if(pendingCnt>=2 && cooldownOver){
       fam=prefer;lastSwitchMs=now;pendingCnt=0;
     }
   }else pendingCnt=0;

   // In the overlap the outgoing curve can be wrong by >60 C on the first
   // incoming frame. Use the plausible curve for that observation only.
   // Do not commit the family, or reinterpret a packet by raw count alone.
   const float candidate=prefer?yH:yL,other=prefer?yL:yH;
   const bool credible=inBand && std::fabs(candidate-prev)<=3.f &&
                       std::fabs(other-prev)>16.f;
   usedHigh=credible?prefer:fam;
   float y=usedHigh?yH:yL;
   // A divider settling frame can be implausible on BOTH curves. Ignore
   // at most one opposing jump per pending switch while the request settles.
   if(inBand && usedHigh==priorUsed && high!=usedHigh &&
      now>=requestAt && now-requestAt<=1200 &&
      (lastGuard==0 || (now>=lastGuard && now-lastGuard>3000)) &&
      ((!usedHigh && yL<prev-4.f && yH>prev+25.f) ||
       (usedHigh && yH>prev+4.f && yL<prev-25.f))){
     guarded=true;lastGuard=lastMs=now;clearTransfer();return prev;
   }

   // At the rising threshold a frame between the two ADC bands can
   // momentarily read 70 C on the low curve, with the high curve >150 C.
   // Ignore one isolated downward innovation only, never a hot reading.
   // The previous low measurement also covers a delayed request/response.
   const bool firstReply=allowTransient && high && !priorFamily &&
                         now>=requestAt && now-requestAt<=1200;
   allowTransient=false;
   const bool approaching=!priorFamily && !priorUsed && rate>0.f && priorCurve>=79.8f;
   const float previousInput=priorCurve;
   priorCurve=y;
   guarded=inBand && !usedHigh && (firstReply || approaching) &&
           (lastGuard==0 || (now>=lastGuard && now-lastGuard>3000)) &&
           yL>=60.f && yL<prev-4.f && yH>prev+25.f;
   if(guarded){
     clearTransfer();lastGuard=lastMs=now;
     return prev;
   }

   // Ease a small opposing jump on the first credible change of curve.
   // On heating, never project a rise. Weight a dip by the EMA's retained
   // fraction and release the correction within 3 s or 1 C. On cooling,
   // match the recent downward slope for a larger observed mismatch and
   // release within 12 s or 4 C. Both corrections can only shrink.
   if(usedHigh!=priorUsed){
     clearTransfer();
     if(credible && usedHigh!=priorFamily &&
        (transferAt==0 || (now>=transferAt && now-transferAt>=1500))){
       const float fall=std::clamp(rate*std::min(dt/.30f,1.f),-.65f,0.f);
       transfer=usedHigh?std::clamp(.70f*(prev-y),0.f,1.f)
                        :std::clamp(prev+fall-y,-1.5f,0.f);
       transferStart=y;transferAt=now;transferLeft=1.f;
     }
   }
   if(transfer!=0.f){
     const uint64_t lifetime=usedHigh?3000:12000;
     if(!fresh || now<transferAt || now-transferAt>=lifetime ||
        y<73.f || y>85.f)clearTransfer();
     else{
       const float timePart=float(now-transferAt)/float(lifetime);
       const float travel=std::fabs(y-transferStart)*(usedHigh?1.f:.25f);
       transferLeft=std::min(transferLeft,std::max(0.f,1.f-std::max(timePart,travel)));
       applied=transfer*transferLeft;
       y+=applied;
       if(transferLeft<=0.f)clearTransfer();
     }
   }

   // Retain the 4 C/s input slew limit and 0.30 EMA. Serial frames read in
   // one scheduler pass share a timestamp and cannot earn extra slew.
   const float maxStep=haveTime && now>=lastMs ? 4.f*dt : 999.f;
   // A pre-EMA clamp of 4 C/s otherwise limits the output to 1.2 C/s.
   // Only accelerate the decline supported by two consecutive high readings.
   float downStep=maxStep;
   if(chargeWindow && fresh && dt>=.05f && dt<=.6f &&
      priorFamily && priorUsed && usedHigh && high &&
      previousInput>85.f && y>85.f && prev>85.f)
     downStep=std::clamp(prev-previousInput,maxStep,maxStep/.30f);
   lastMs=now;haveTime=true;
   const float delta=y-prev;
   if(delta>maxStep)y=prev+maxStep;
   else if(delta< -downStep)y=prev-downStep;
   y=prev+.30f*(y-prev);
   if(fresh && dt>=.05f && usedHigh==priorUsed){
     const float velocity=std::clamp((y-prev)/dt,-1.2f,1.2f);
     rate+=dt/(.75f+dt)*(velocity-rate);
   }
   // Clamp to sane bounds
   if (y < -10.0f) y = -10.0f;
   if (y > 300.0f) y = 300.0f;
 
   prev = y;
   return y;
 }

 float decode(uint16_t raw,int panel,uint64_t now,bool chargeWindow=false){
  const bool before=high;
  const float t=atom(raw,panel,now,chargeWindow);
  if(t<=78)high=false;else if(t>=80)high=true;
  if(before!=high){
    requestAt=now;allowTransient=panel<0 && std::isfinite(t);
  }
  return t;
 }

};
struct Core {
 Source owner=Source::Local;Decoder decoder;
 // Mode grants permission. Only an active HiBean heat command delegates
 // supervision. Local fan/marker changes must not renew or cancel that timer.
 bool bleHeating=false,blePush=false;
 bool bleWatchExpired(uint64_t now)const{
  return owner==Source::Ble&&bleHeating&&now>=lastRemote&&now-lastRemote>15000;
 }
 void bleLost(bool timeout){
  if(owner!=Source::Ble||!bleHeating)return;
  stop(true);owner=Source::Local;++controlEpoch;
  notice=timeout?"HiBean timeout - heat off; cooling":"HiBean disconnected - heat off; cooling";
 }
 bool maintenance=false,networkActive=false;uint32_t controlEpoch=1;int networkClient=-1;
 bool ownsNetwork(Source s,int client,uint32_t epoch)const{return networkActive&&owner==s&&networkClient==client&&controlEpoch==epoch;}
 bool claimNetwork(Source s,int client,uint64_t now){if(maintenance||!networkOwner()||owner!=s||(networkActive&&networkClient!=client))return false;networkClient=client;networkActive=true;lastRemote=now;return true;}
 // Web and touchscreen commands share the on-device standalone controller.
 bool canUseWeb(uint64_t now)const{return !maintenance&&(!fault||faultRestartReady(now))&&fresh(now)&&!panelLive(now);}
 uint32_t controlRevision=1;
 // Accepted manual commands leave the on-device controller in charge.
 // Browsers have no exclusive lease and their departure cannot stop a roast.
 void takeLocalControl(uint64_t now,bool announce=true){
  if(owner==Source::Local&&!networkActive)return;
  owner=Source::Local;bleHeating=false;networkActive=false;networkClient=-1;++controlEpoch;++controlRevision;lastRemote=now;
  if(announce)notice=running?"Screen + Web - roast continued":"Screen + Web - outputs retained";
 }
 void disconnectNetwork(Source s,int client,uint32_t epoch){if(!ownsNetwork(s,client,epoch))return;stop(true);owner=Source::Local;bleHeating=false;networkActive=false;networkClient=-1;++controlEpoch;notice="Network controller disconnected - cooling";}
 bool networkOwner()const{return owner==Source::ArtisanWS;}
 bool updateAllowed(uint64_t now)const{return canIdle()&&!armed&&!panelLive(now);}
 // A sensor is not an output controller. Pairing never changes ownership.
 bool meterPairingAllowed(uint64_t now)const{return !maintenance&&!fault&&!assist.calBusy()&&!panelLive(now);}
 bool networkSetupAllowed(uint64_t now)const{return !assist.busy()&&!maintenance&&(owner==Source::Local||(owner==Source::Web&&!networkActive))&&!running&&!heat&&!fan&&!drum&&!cooling&&!pid&&!fault&&!armed&&!panelLive(now);}
 bool beginNetworkSetup(uint64_t now){if(!networkSetupAllowed(now))return false;maintenance=true;return true;}
 bool beginUpdate(uint64_t now){if(maintenance||!updateAllowed(now))return false;maintenance=true;return true;}
 void endUpdate(){maintenance=false;}
 std::array<uint8_t,32> rxRecent{};size_t rxRecentCount=0;std::array<uint8_t,11> rxBad{};uint8_t rxExpected=0;
 uint32_t framingErrors=0,parityErrors=0,fifoOverflows=0,bufferFull=0,breaks=0;
 uint32_t rxBytes=0,badChecksums=0,validPackets=0,rejectedTemps=0; uint16_t rawTemp=0; uint64_t packetAt=0;
 ControlSettings control;StandardPid standardPid;Ladrc adrc;RoastAssist assist;
 PreheatPlan warmup;
 bool preheating=false,preheatReady=false;float preheatTarget=200;
 uint64_t preheatStarted=0,preheatInBand=0;
 float pidMax=70, slew=10,pidSlewOutput=0;
 uint64_t faultHealthySince=0;float faultRestartBelow=235;
 float temp=NAN,ror=NAN,setpoint=180,kp=12,ki=1.5,kd=5,integral=0,prevInput=NAN;
 uint8_t heat=0,fan=0,drum=0,filter=5,manual=0;
 bool cooling=false,pid=false,fault=false,running=false,armed=false,autoUsed=false,fahrenheit[5]={};
 std::array<Sample,16> live{};size_t liveCount=0;uint64_t lastLive=0;
 uint64_t lastRx=0,lastRemote=0,lastPid=0,started=0,lastSample=0;
 int panel=-1;uint64_t panelSeen=0;bool panelPresent=false;
 std::array<float,EventCount> eventTemps{{NAN,NAN,NAN,NAN,NAN,NAN}};
 int32_t turning=-1; float turningTemp=NAN;
 std::array<int32_t,EventCount> events{{-1,-1,-1,-1,-1,-1}};
 static constexpr size_t MaxSamples=3601;
 // Fixed length. Allocate once before the tasks start. Large allocations
 // on the VIEWE use PSRAM, leaving internal RAM for radio/DMA and stacks.
 std::vector<Sample> samples=std::vector<Sample>(MaxSamples);
 size_t count=0;uint32_t session=0;
 std::string beans,notes; float weight=0;
 std::string notice="Ready - verify temperature before heating";
 bool canIdle()const{return !assist.busy()&&owner==Source::Local&&!running&&!heat&&!fan&&!drum&&!cooling&&!pid&&!fault;}
 bool fresh(uint64_t now)const{return std::isfinite(temp)&&now-lastRx<=3000;}
 bool panelLive(uint64_t now)const{return panelPresent&&now-panelSeen<=2000;}
 bool faultRestartReady(uint64_t now)const{return fault&&faultHealthySince&&now-faultHealthySince>=3000&&lastRx>=faultHealthySince+2000&&fresh(now)&&temp<=faultRestartBelow&&!panelLive(now)&&!maintenance;}
 void raiseFault(const char*message,float restartBelow=235){if(owner==Source::Ble){owner=Source::Local;++controlEpoch;}faultRestartBelow=fault?std::min(faultRestartBelow,restartBelow):restartBelow;fault=true;faultHealthySince=0;stop(true);notice=message;}
 bool recoverFault(Source src,uint64_t now){if(!fault)return true;if((src!=Source::Local&&src!=Source::Web)||!faultRestartReady(now))return false;fault=false;faultHealthySince=0;faultRestartBelow=235;notice="Temperature recovered - control resumed by user";return true;}
 // Only the UI task owns the ESP-NOW state. Never replay a delayed request.
 door::Gate beanDoor;
 uint64_t releaseAt=0;
 bool chutePending=false;
 bool chuteAllowed(uint64_t now)const{
  return running && !fault && !maintenance && !cooling && drum && fresh(now)
      && now>=started && now-started<=250;
 }
 bool takeChuteRequest(uint64_t now){
  bool send=chutePending && chuteAllowed(now);
  chutePending=false;
  return send;
 }
 void stop(bool cool=false){chutePending=false;bleHeating=false;if(assist.calBusy()&&!assist.internalStop)cool=true;assist.onStop(*this);clearPreheat();++controlRevision;heat=manual=0;pid=false;integral=0;cooling=cool;fan=cool?100:0;drum=cool?2:0;armed=false;autoUsed=false;}
 void select(Source s,uint64_t now){
  assist.clock(now);if(s==Source::Web)s=Source::Local;
  if(maintenance){notice="Firmware update in progress";return;}
  if(s==owner)return;
  if(s==Source::Local){takeLocalControl(now);return;}
  if(s==Source::Ble){
   if(assist.busy()||fault){notice="Finish Assist or resolve the fault before joining HiBean";return;}
   if(owner!=Source::Local){notice="Select Standalone before joining HiBean";return;}
   owner=s;bleHeating=false;++controlEpoch;++controlRevision;
   notice="HiBean + screen + web - controls shared";return;
  }
  stop();owner=s;networkActive=false;networkClient=-1;++controlEpoch;lastRemote=now;notice="Control changed; heat off";
 }
 DecoderLog trace;
 void logDecoder(uint64_t now,unsigned kind){
  if(!running||!trace.rows)return;
  bool ok=fresh(now);
  trace.add({uint32_t(now>=started?now-started:0),validPackets,
   temp,ror,rawTemp,uint8_t(kind),heat,fan,uint8_t(decoder.usedHigh),uint8_t(decoder.high),
   uint8_t(decoder.guarded),uint8_t(ok)});
 }
 void receive(const uint8_t *p,uint64_t now){
  assist.clock(now);
  ++validPackets;packetAt=now;rawTemp=uint16_t(p[2])*256+p[3];
  const bool chargeWindow=running&&now>=started&&now-started<180000;
  const float t=decoder.decode(rawTemp,panelLive(now)?panel:-1,now,chargeWindow);
  if(!std::isfinite(t)||t< -10||t>300){++rejectedTemps;temp=NAN;logDecoder(now,DecoderLog::Packet);raiseFault("Invalid temperature - heat off");return;}
  if(fault&&now-lastRx>3000)faultHealthySince=0;
  temp=t;lastRx=now;logDecoder(now,DecoderLog::Packet);
 }
 uint32_t elapsed(uint64_t now)const{return events[Drop]>=0?events[Drop]:running?uint32_t((now>=started?now-started:0)/1000):count?samples[count-1].sec:0;}
 void clearPreheat(){warmup.clear();preheating=false;preheatReady=false;preheatInBand=0;}
 bool controllerReady(uint64_t now)const{return control.valid()&&fresh(now)&&(!fault||faultRestartReady(now))&&!panelLive(now)&&!maintenance&&temp<=240&&(control.kind!=2||control.b0>0);}
 void startController(uint64_t now){
  pid=true;cooling=false;armed=true;autoUsed=false;lastPid=now;pidSlewOutput=heat;
  integral=std::clamp(float(heat)-kp*(setpoint-temp),-pidMax,pidMax);prevInput=temp;
  if(control.kind==1)standardPid.begin(temp,setpoint,heat,kp,ki,kd,pidMax,int(control.periodMs),now);
  if(control.kind==2)adrc.begin(temp,setpoint,heat,control);
 }
 std::string controlConfigLine()const{
  char b[256];std::snprintf(b,sizeof b,"CONTROL;CONFIG;%d;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g;%.6g",control.kind,kp,ki,kd,pidMax,slew,control.periodMs,control.b0,control.wc,control.wo,control.preheatFan,control.readyBand,control.readySeconds,control.timeoutMinutes);return b;
 }
 bool mark(Event e,uint64_t now){
  if(e==Charge){
#ifdef ESP_PLATFORM
   beanDoor.enabled=true;
#endif
   if(!beanDoor.canCharge(now)){notice="Check door, tap LOCK then confirm closed";return false;}
   beanDoor.confirmed=false;releaseAt=0;
   if(assist.calBusy()){notice="Finish calibration before charging";return false;}if(running){notice="Roast already recording";return false;}if(preheating){if(warmup.quick)heat=0;pid=false;manual=heat;clearPreheat();++controlRevision;}events.fill(-1);count=0;eventTemps.fill(NAN);turning=-1;turningTemp=NAN;started=now;lastSample=now;running=true;assist.manualChanges=0;++session;assist.arc.charge(session);++controlRevision;events[Charge]=0;eventTemps[Charge]=fresh(now)?temp:NAN;ror=NAN;trace.total=trace.lost=0;logDecoder(now,DecoderLog::Start);notice="Recording roast";return true;}
  if(!running||events[e]>=0){notice="Start roast or milestone already marked";return false;}
  if((e==FCe||e==SCs)&&events[FCs]<0){notice="Mark first crack start first";return false;}
  if(e==Dry&&events[FCs]>=0){notice="Dry end must precede first crack";return false;}
  ++controlRevision;events[e]=elapsed(now);eventTemps[e]=fresh(now)?temp:NAN;
  logDecoder(now,DecoderLog::Start+unsigned(e));
  if(e==Drop){running=false;stop(true);notice="Dropped - cooling; roast retained";}
  else notice=eventNames[e];
  return true;
 }
 void tick(uint64_t now){
  assist.tick(*this,now);
  if(!fresh(now)&&(heat||pid))raiseFault("Telemetry lost - heat off; retry after readings recover");
  if(bleWatchExpired(now))bleLost(true);
  if(owner!=Source::Local&&owner!=Source::Ble&&(!networkOwner()||networkActive)&&now>=lastRemote&&now-lastRemote>15000){stop(true);owner=Source::Local;networkActive=false;++controlEpoch;notice="Remote timeout - heat off; local control";}
  if(panelLive(now)&&(heat||pid)){stop();notice="Original panel active; ESP output paused";}
  if(pid&&(temp>240||(preheating&&temp>setpoint+20)))raiseFault("Automatic temperature limit exceeded - cooling",(preheating?std::min(240.f,setpoint+20):240.f)-5);
  if(preheating&&now>=preheatStarted&&now-preheatStarted>=uint64_t(control.timeoutMinutes*60000)){stop(true);notice="Preheat time limit reached - cooling";}
  if(preheating&&warmup.quick&&temp>setpoint+5)
   raiseFault("Quick PI exceeded target + 5 C - cooling",setpoint);
  if(preheating&&warmup.fast)warmup.observe(temp,lastRx);
  if(preheating&&warmup.holdUntil&&now>=warmup.holdUntil){
   stop(true);notice="Preheat hold finished - heat off; cooling";
  }
  if(pid&&!assist.profileActive()&&fresh(now)&&!fault&&now>=lastPid&&now-lastPid>=uint64_t(control.periodMs)){
   float dt=lastPid?std::clamp(float(now-lastPid)/1000.f,.1f,2.f):control.periodMs/1000;lastPid=now;
   const float cap=warmup.limit(pidMax);
   if(warmup.ramping&&heat>=.95f*cap)warmup.peakRise=std::max(warmup.peakRise,warmup.rise);
   const bool predict=preheating&&warmup.predictive;
   const float predicted=predict?warmup.forecast(slew,heat):warmup.projectedRise(slew,heat);
   const float gap=setpoint-temp;
   if(!warmup.quick&&warmup.ramping&&gap<=std::max(predict?40.f:12.f,predicted+14.f)){
    // Re-seed the controller from actual output, never integrate during boost.
    warmup.ramping=false;startController(now);
    integral=warmup.bias(heat);
    if(control.kind==1)standardPid.begin(temp,setpoint,integral,kp,ki,kd,cap,int(control.periodMs),now);
   }
   double output=0;
   // Fast mode uses a conservative approach to target. Leave the stored
   // gains and ordinary preheat/roasting PID untouched.
   // Predictive mode uses capped PI with rise feedback in place of D.
   const float pg=predict?std::min(kp,.85f):warmup.fast?std::min(kp,1.6f):kp;
   const float ig=predict?std::min(ki,.0066f):warmup.fast?std::min(ki,.055f):ki;
   const float dg=predict?0.f:warmup.fast?std::min(kd,3.f):kd;
   const float approach=predict?setpoint-std::clamp(warmup.rise,-.1f,10.f)*6.f:
                        setpoint-(warmup.fast?8.f*std::max(-.5f,warmup.rise):0.f);
   if(preheating&&warmup.quick)
    output=warmup.quickStep(gap,slew,heat,dt,cap,kp);
   else if(warmup.ramping)output=cap;
   else if(control.kind==0){
    float error=approach-temp,d=std::isfinite(prevInput)?(temp-prevInput)/dt:0;
    float candidate=std::clamp(integral+ig*error*dt,-cap,cap),u=pg*error+candidate-dg*d;
    // Do not wind up while upward slew or stored heat limits output.
    const bool constrained=predict&&error>0&&(u>pidSlewOutput+slew*dt || predicted>gap);
    if(!constrained&&((u>=0&&u<=cap)||(u>cap&&error<0)||(u<0&&error>0)))integral=candidate;
    output=pg*error+integral-dg*d;prevInput=temp;
    if(predict&&warmup.rise>0){
     // Taper the request when estimated coasting would cross target.
     output-=std::max(0.f,predicted-gap)*.12f;
    }
   }else if(control.kind==1)output=standardPid.step(temp,approach,pg,ig,dg,cap,int(control.periodMs),now);
   else output=adrc.step(temp,setpoint,heat,dt,control);
   if(!std::isfinite(output))raiseFault("Controller calculation invalid - cooling");
   else {
    // Reduce the request when momentum would take BT through the target.
    if(warmup.fast&&control.kind==2&&!warmup.ramping&&warmup.rise>0){
     float trim=std::clamp((predicted-gap+3.f)/10.f,0.f,1.f);
     output=std::min(output,double(cap*(1-trim)));
    }
    output=std::clamp(output,0.,double(cap));pidSlewOutput=std::clamp(pidSlewOutput,0.f,cap);
    const float down=predict&&predicted>gap?std::max(slew,std::min(2*slew,10.f)):slew;
    pidSlewOutput=std::clamp(output,double(std::max(0.f,pidSlewOutput-down*dt)),double(std::min(cap,pidSlewOutput+slew*dt)));
    heat=uint8_t(pidSlewOutput);
   }
  }
  if(fault){if(fresh(now)&&temp<=faultRestartBelow&&!panelLive(now)&&!maintenance){if(!faultHealthySince)faultHealthySince=now;}else faultHealthySince=0;}
  if(preheating){
   if(fresh(now)&&(!(warmup.predictive||warmup.quick)||warmup.settled())&&std::fabs(temp-setpoint)<=control.readyBand){if(!preheatInBand)preheatInBand=now;preheatReady=now>=preheatInBand&&now-preheatInBand>=uint64_t(control.readySeconds*1000);}
   else {preheatInBand=0;preheatReady=false;}
   if(preheatReady&&warmup.minutes&&!warmup.holdUntil)
    warmup.holdUntil=now+uint64_t(warmup.minutes)*60000;
  }
  if(now-lastLive>=1000){lastLive=now;ror=NAN;
   if(liveCount>=15&&fresh(now)){auto&s=live[(liveCount-15)%16];uint32_t sec=now/1000;if(std::isfinite(s.temp)&&sec>s.sec)ror=(temp-s.temp)*60.f/(sec-s.sec);}
   live[liveCount++%16]={uint32_t(now/1000),fresh(now)?temp:NAN,ror,heat,fan};
  }
  if(!fresh(now)){ror=NAN;}
  if(running&&now>=lastSample&&now-lastSample>=1000){lastSample=now;
   if(count==MaxSamples || elapsed(now)>3600){logDecoder(now,DecoderLog::Limit);running=false;stop(true);notice="60 minute recording limit - cooling";return;}
   uint32_t sec=elapsed(now);
   samples[count++]={sec,fresh(now)?temp:NAN,ror,heat,fan,drum,cooling};
   if(fresh(now)&&sec<=180&&(turning<0||temp<turningTemp)){turning=sec;turningTemp=temp;}
  }
 }
 std::array<uint8_t,11> packet(uint64_t now){
  uint8_t state=0,f=fan;
  if(cooling)state=temp>50?0x0e:0x08;
  else if(heat||fan||drum)state=5;
  else if(armed&&!autoUsed&&temp>50){state=6;f=100;}
  else if(armed&&temp<=50)autoUsed=true;
  std::array<uint8_t,11> p{{0xfe,0xef,filter,0,uint8_t(fault||!fresh(now)?0:heat),f,uint8_t(f?2:drum),uint8_t((decoder.high?0x30:0x20)|state),0xaa,0x55,0}};
  for(int i=0;i<10;i++)p[10]+=p[i];
  return p;
 }
 std::string tc4Status(Source src,uint64_t now)const{
  char b[96];float t=fresh(now)?temp:NAN;if(fahrenheit[int(src)])t=t*1.8f+32;
  std::snprintf(b,sizeof b,"0,%.1f,%.1f,%u,%u\r\n",t,t,heat,fan);return b;
 }
 // Called under the same mutex as command application. Reject a delayed web
 // edit after a screen/other-browser change, especially an emergency stop.
 std::string webCommand(const std::string &line,uint32_t epoch,uint32_t revision,uint64_t now){
  const bool emergency=line=="ESTOP"||line=="OFF"||line=="COOL;100"||line=="PREHEAT;CANCEL";
  if(!emergency&&(epoch!=controlEpoch||revision!=controlRevision))
   return "# ERR Controls changed. Review the current values and adjust again.\r\n";
  return command(line,Source::Web,now);
 }
 std::string command(std::string line,Source src,uint64_t now){
  assist.clock(now);
  while(!line.empty()&&(line.back()=='\r'||line.back()=='\n'||line.back()==' '))line.pop_back();
  for(char &c:line)if(c>='a'&&c<='z')c-=32;
  auto split=line.find(';');std::string cmd=line.substr(0,split),arg=split==std::string::npos?"":line.substr(split+1);
  auto applied=[&](bool preserveNotice=false)->std::string{
   ++controlRevision;
   if(owner==Source::Ble){
    if(src==Source::Ble)lastRemote=now;
    if(!pid&&!heat)bleHeating=false;
    else if(cmd=="OT1"||cmd=="PREHEAT"||(cmd=="PID"&&arg=="ON"))bleHeating=src==Source::Ble;
    else if(cmd=="PID"&&pid&&src==Source::Ble)bleHeating=true;
   }else if((src==Source::Local||src==Source::Web)&&owner!=Source::Local)takeLocalControl(now,!preserveNotice);
   return {};
  };
  if(bleWatchExpired(now)){
   bleLost(true);
   if(cmd!="READ"&&cmd!="OFF"&&cmd!="ESTOP"&&!(cmd=="COOL"&&arg=="100")&&!(cmd=="PREHEAT"&&arg=="CANCEL"))
    return "# ERR HiBean timeout - heat stopped; review cooling\r\n";
  }
  if(src==owner&&src!=Source::Ble)lastRemote=now;
  if(cmd=="READ"){
   if(src==Source::Ble&&(line=="READ"||line=="READ;"||line=="READ;POLL")){
    // The optional TC4 profile matches one reply to each request. It must
    // never mistake an unsolicited notification for a write verification.
    blePush=line!="READ;POLL";
    if(!blePush)fahrenheit[int(src)]=false;
    if(owner==src)lastRemote=now;
   }
   return tc4Status(src,now);
  }
  if(cmd=="CHAN")return "# Active channels set to 2100\r\n";
  if(cmd=="UNITS"){if(arg!="C"&&arg!="F")return "# ERR units\r\n";fahrenheit[int(src)]=arg=="F";return {};}
  if(cmd=="OFF"||cmd=="ESTOP"){recoverFault(src,now);stop(cmd=="ESTOP");notice=fault?"Heat stopped - temperature fault still active":"Heat stopped";return applied(true);}
  if(cmd=="COOL"&&arg=="100"){stop(true);notice="Cooling";return applied(true);}

  if(cmd=="PREHEAT"&&arg=="CANCEL"&&assist.calBusy()){stop(true);notice=assist.message;return applied(true);}
  if(cmd=="PREHEAT"&&arg=="CANCEL"){assist.onStop(*this);clearPreheat();pid=false;heat=manual=0;integral=0;notice="Preheat cancelled - heat off";return applied(true);}
  if(maintenance)return "# ERR firmware update in progress\r\n";
  if(line=="NEWROAST"){
   if(src!=Source::Local&&src!=Source::Web)return "# ERR confirm New roast on screen or web\r\n";
   if(assist.busy())return "# ERR stop the profile or calibration first\r\n";
   // Never clear a safety latch or silently disable cooling. End an
   // unfinished recording without inventing a DROP or logging a new CHARGE.
   logDecoder(now,DecoderLog::Reset);
   if(heat||pid||running||cooling||fault)stop(true);
   running=false;started=lastSample=0;events.fill(-1);eventTemps.fill(NAN);
   count=0;turning=-1;turningTemp=NAN;assist.manualChanges=0;
   notice=fault?"Heat off - resolve temperature fault first":
          cooling?"New roast - finish cooling, then tap PREHEAT":"New roast - choose PREHEAT or CHARGE";
   return applied(true);
  }
  if(src==Source::Web&&!canUseWeb(now))return "# ERR wait for healthy temperature and cooling; check original panel\r\n";
  if(cmd=="PREHEAT"){
   if(src!=Source::Local&&src!=Source::Web)return "# ERR use screen or web preheat\r\n";
   // Legacy PREHEAT;target stays PID-only with the original overall timeout.
   // Extended PREHEAT;target;0|80;minutes is an explicit, bounded request.
   const bool quick=arg.size()>6&&arg.compare(arg.size()-6,6,";QUICK")==0;
   const bool predictive=arg.size()>8 && arg.compare(arg.size()-8,8,";PREDICT")==0;
   if(predictive&&(src!=Source::Local||control.kind!=0))
    return "# ERR predictive preheat needs local Cubean PID\r\n";
   const bool extended=arg.find(';')!=std::string::npos;
   float v[3]={};
   if(!parseControlNumbers(quick?arg.substr(0,arg.size()-6):predictive?arg.substr(0,arg.size()-8):arg,v,extended?3:1)||v[0]<80||v[0]>220)
    return "# ERR preheat target 80..220 C\r\n";
   if((predictive&&v[1]!=80)||(v[1]!=0&&v[1]!=80)||v[2]!=std::floor(v[2])||v[2]<0||v[2]>PreheatPlan::MaxMinutes||
      v[2]*60+control.readySeconds>=control.timeoutMinutes*60)
    return "# ERR choose 0-15 hold minutes below total preheat limit\r\n";
   const float target=v[0];
   // For sTune PI, b0=K/tau and Ki=1/(1.2*tau). Only accept
   // matching verified preheat gains, even if the operating ceiling changed.
   float quickGain=0;
   if(quick){
    bool matched=false;
    for(unsigned i=0;i<assist.saved.presetCount;++i){
     const auto &p=assist.saved.presets[i];
     if(p.verified&&p.control.kind==1&&!std::strcmp(p.scope,"preheat")&&
        std::fabs(p.kp-kp)<.00001f&&std::fabs(p.ki-ki)<.00000051f&&p.kd==kd&&
        std::fabs(p.control.b0-control.b0)<.00000051f&&
        p.testedFan==control.preheatFan){matched=true;break;}
    }
    if(!matched||v[1]!=80||control.kind!=1||ki<=0||kd!=0||kp<2||
       control.periodMs!=1000||slew<5||target<180||target>210||temp>=target||
       fan>control.preheatFan||fault||pid||heat)
     return "# ERR Quick PI needs idle, verified sTune PI, matching fan, 1 s period and 180-210 C above BT\r\n";
    quickGain=control.b0/(1.2f*ki);
    if(!(quickGain>=4.5f&&quickGain<=7.5f))return "# ERR Quick PI model outside tested range\r\n";
   }
   if(assist.busy())return "# ERR finish or stop the profile/calibration first\r\n";
   if(running||cooling)return "# ERR finish the roast and cooling before preheating\r\n";
   if(!controllerReady(now))return "# ERR wait for healthy temperature and configure the selected controller\r\n";
   if(temp>target+20)return "# ERR temperature above preheat limit; cool first\r\n";
   if(!recoverFault(src,now))return "# ERR temperature fault still active\r\n";
   if(!preheating)preheatStarted=now; // Target edits cannot extend the hard deadline.
   preheatTarget=setpoint=target;preheatInBand=0;preheatReady=false;preheating=true;
   warmup.start(v[1]==80,target-temp,temp,lastRx);
   warmup.predictive=predictive;
   if(quick){
    warmup.quick=true;
    warmup.quickBias=(target-25.f)/quickGain;
   }
   if(predictive&&target-temp<=40.f)warmup.ramping=false;
   warmup.minutes=int(v[2]);
   if(extended&&!predictive&&!quick){warmup.preferFast=warmup.fast;warmup.preferredMinutes=warmup.minutes;}
   fan=std::max(fan,uint8_t(control.preheatFan));drum=2;startController(now);
   if(warmup.fast&&!warmup.ramping)integral=std::min(float(heat),warmup.limit(pidMax));
   notice=quick?"Quick PI - CHARGE turns heat off":"Preheating - Charge returns to manual heat";return applied(true);
  }
  if(cmd=="CONTROL"){
   if(src!=Source::Local&&src!=Source::Web)return "# ERR use screen or web advanced controls\r\n";
   if(arg.rfind("CONFIG;",0)!=0)return "# ERR control configuration\r\n";
   if(running||assist.busy())return "# ERR finish the roast/test before changing settings\r\n";
   if(pid)return "# ERR turn automatic control off before changing its settings\r\n";
   float v[14];if(!parseControlNumbers(arg.substr(7),v,14))return "# ERR invalid control settings\r\n";
   if(v[0]<0||v[0]>2||v[0]!=std::floor(v[0]))return "# ERR controller selection\r\n";
   ControlSettings next;next.kind=int(v[0]);next.periodMs=v[6];next.b0=v[7];next.wc=v[8];next.wo=v[9];next.preheatFan=v[10];next.readyBand=v[11];next.readySeconds=v[12];next.timeoutMinutes=v[13];
   if(v[0]!=next.kind||!next.valid()||v[1]<0||v[1]>100||v[2]<0||v[2]>100||v[3]<0||v[3]>100||v[4]<1||v[4]>100||v[5]<1||v[5]>100)return "# ERR control settings out of range\r\n";
   control=next;kp=v[1];ki=v[2];kd=v[3];pidMax=v[4];slew=v[5];notice="Controller settings applied";return applied(true);
  }
  if(cmd=="MARK"){
   if(src!=Source::Local&&src!=Source::Web&&src!=owner)return "# ERR control ownership\r\n";
   for(int i=0;i<EventCount;i++){
    std::string e=eventNames[i];for(char &c:e)if(c>='a'&&c<='z')c-=32;
    if(arg==e){
     if(!mark(Event(i),now))return "# ERR "+notice+"\r\n";
     // Local touchscreen and web (including Cubean Connect) share this path.
     if(i==Drop&&beanDoor.enabled&&(src==Source::Local||src==Source::Web)){
      beanDoor.confirmed=false;
      if(beanDoor.online(now)&&!beanDoor.waiting)releaseAt=now;
      else {beanDoor.missed=true;notice="Door offline - release manually";}
     }
     if(i==Charge)chutePending=(src==Source::Local||src==Source::Web)&&chuteAllowed(now);
     return i==Drop?applied(true):std::string{};
    }
   }
   return "# ERR milestone\r\n";
  }
  if(src!=owner&&src!=Source::Local&&src!=Source::Web)return "# ERR select this control mode on screen\r\n";
  // Consume a manual control as cancellation. Do not reapply its heat command
  // immediately after restoring the original preset and starting cooling.
  if(assist.calBusy()&&((cmd=="PID"&&arg=="OFF")||cmd=="OT1"||cmd=="OT2"||cmd=="DRUM"||cmd=="COOL"||cmd=="FILTER")){
   assist.manual(*this);notice=assist.message;return applied(true);
  }
  if(src==Source::Ble&&cooling&&((cmd=="PID"&&arg=="ON")||(cmd=="OT1"&&arg!="0")||cmd=="OT2"||cmd=="DRUM"))
   return "# ERR finish cooling before adjusting outputs\r\n";
  if(cmd=="PID"){
   if(arg=="OFF"){assist.manual(*this);clearPreheat();pid=false;heat=manual=0;return applied();}
   if(preheating)return "# ERR use Preheat to change the hold, or cancel it first\r\n";
   if(arg=="ON"){if(assist.busy())return "# ERR use profile Resume or finish calibration\r\n";if(!controllerReady(now))return "# ERR wait for healthy temperature and configure the selected controller\r\n";if(!recoverFault(src,now))return "# ERR restart from screen or web after temperature recovers\r\n";clearPreheat();startController(now);return applied();}
   if(assist.busy())return "# ERR pause or finish the automatic operation first\r\n";
   auto semi=arg.find(';');if(semi==std::string::npos)return "# ERR PID format\r\n";
   char *end;float val=std::strtof(arg.c_str()+semi+1,&end);if(end==arg.c_str()+semi+1||*end||!std::isfinite(val)||val<0)return "# ERR PID value\r\n";
   auto key=arg.substr(0,semi);
   if(key=="SV"){if(fahrenheit[int(src)])val=(val-32)/1.8f;if(val<=0||val>220)return "# ERR setpoint\r\n";setpoint=val;preheatInBand=0;preheatReady=false;}
   else if(key=="MAX"&&val>=1&&val<=100)pidMax=val;else if(key=="SLEW"&&val>=1&&val<=100)slew=val;
   else if(key=="KP"&&val<=100)kp=val;else if(key=="KI"&&val<=100)ki=val;else if(key=="KD"&&val<=100)kd=val;else return "# ERR PID parameter\r\n";
   return applied();
  }
  if(arg.empty())return "# ERR missing value\r\n";
  char *end;long v=std::strtol(arg.c_str(),&end,10);if(end==arg.c_str()||*end||v<0||v>100)return "# ERR value 0..100\r\n";
  if(cmd=="OT1"){
   if(v&&(!fresh(now)||panelLive(now)))return "# ERR temperature or panel\r\n";
   if(v&&!recoverFault(src,now))return "# ERR wait for healthy temperature and restart from screen or web\r\n";
   assist.manual(*this);clearPreheat();pid=false;heat=manual=v;if(v){cooling=false;armed=true;autoUsed=false;}
  }else if(cmd=="OT2"){if(preheating){if(v>0&&v<control.preheatFan)return "# ERR fan below configured preheat minimum\r\n";preheatInBand=0;preheatReady=false;if(v==0){clearPreheat();pid=false;heat=manual=0;}}assist.manual(*this);fan=v;}
  else if(cmd=="DRUM"){if(preheating&&v==0){clearPreheat();pid=false;heat=manual=0;}assist.manual(*this);drum=v?2:0;}
  else if(cmd=="FILTER"){if(v<1||v>5)return "# ERR filter 1..5\r\n";filter=v;}
  else if(cmd=="COOL"){if(v)stop(true);else if(cooling){if(fault&&!recoverFault(src,now))return "# ERR wait for temperature recovery\r\n";assist.manual(*this);cooling=false;fan=0;}}
  else return "# ERR unknown command\r\n";
  return applied();
 }
};
struct Lines {
 std::string pending;bool overflow=false;
 template<class F>void feed(const uint8_t *p,size_t n,F emit){for(size_t i=0;i<n;i++){
  char c=char(p[i]);if(c=='\r'||c=='\n'){if(!overflow&&!pending.empty())emit(pending);pending.clear();overflow=false;}
  else if(!overflow){if(pending.size()>=127){pending.clear();overflow=true;}else pending+=c;}
 }}
};
}
