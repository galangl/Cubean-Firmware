// Frozen baseline from Full 0.11.0, for host comparison only.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace before0111 {
struct Decoder {
 bool high=false;
 float prev=NAN; bool fam=false,pendingFam=false; uint8_t pendingCnt=0;
 uint64_t lastSwitchMs=0,lastMs=0;
 float atom(uint16_t raw,int panel,uint64_t now){
  // Never turn invalid ADC samples into a synthetic or held temperature.
  if(raw==0||raw>=4095)return NAN;
  if(panel>=0){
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
     fam  = false;
     prev = yL;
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
 
   // ---- Debounce family switching ----



 

   const bool cooldownOver = (now - lastSwitchMs) >= 1500; // 1.5 s
 
   if (prefer != fam) {
     if (pendingFam != prefer) { pendingFam = prefer; pendingCnt = 1; }
     else if (pendingCnt < 2)  { ++pendingCnt; }
 
     if (pendingCnt >= 2 && cooldownOver) {
       fam = prefer;
       lastSwitchMs = now;
       pendingCnt = 0;
     }
   } else {
     pendingCnt = 0; // stable
   }
 
   // ---- Evaluate with the (possibly updated) family ----
   float y = (fam == false) ? yL : yH;
 
   // ---- Rate limit & light smoothing ----

   const uint32_t dtMs = (lastMs == 0) ? 0 : (now - lastMs);
   lastMs = now;
 
   // Allow up to ~4 °C/s (tune for your sensor dynamics)
   constexpr float RATE_LIMIT_C_PER_S = 4.0f;
   const float maxStep = (dtMs ? RATE_LIMIT_C_PER_S * (dtMs / 1000.0f) : 999.0f);
 
   float delta = y - prev;
   if (delta >  maxStep) y = prev + maxStep;
   if (delta < -maxStep) y = prev - maxStep;
 
   // EMA smoothing (light)
   constexpr float ALPHA = 0.30f; // 0..1 (higher = snappier)
   y = prev + ALPHA * (y - prev);
 
   // Clamp to sane bounds
   if (y < -10.0f) y = -10.0f;
   if (y > 300.0f) y = 300.0f;
 
   prev = y;
   return y;
 }

 float decode(uint16_t raw,int panel,uint64_t now){
  float t=atom(raw,panel,now);if(t<=78)high=false;else if(t>=80)high=true;return t;
 }

};
}
