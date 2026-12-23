#pragma once
#include <stdint.h>
struct ChuteCycle {
 static constexpr int openUs=500, closeUs=1000;
 static constexpr uint32_t duration=10000;
 int output=0;
 bool active=false, fault=false;
 uint32_t started=0,lastClose=0;
 bool closedOnce=false;
 using Driver=bool(*)(int);
 bool close(uint32_t now,Driver set){
   if(!set(closeUs)){fault=true;return false;}
   output=closeUs; active=false; fault=false; closedOnce=true; lastClose=now; return true;
 }
 bool load(uint32_t now,Driver set){
   if(active||fault||(closedOnce && uint32_t(now-lastClose)<1000))return false;
   if(!set(openUs)){fault=true;return false;}
   started=now;output=openUs;active=true;return true;
 }
 uint32_t remaining(uint32_t now) const {
   uint32_t elapsed=now-started;
   return active && elapsed<duration ? duration-elapsed : 0;
 }
 void tick(uint32_t now,Driver set){
   if(active && (fault||!remaining(now)))close(now,set);
 }
};
