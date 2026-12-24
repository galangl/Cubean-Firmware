#include <initializer_list>
#include "Chute/cycle.hpp"
#include <cassert>
int pulse=0;
bool drive(int us){pulse=us;return true;}
bool fail(int){return false;}
int main(){
 for(uint32_t t: {0u,4294963000u}){
 ChuteCycle c;assert(!c.output);assert(c.load(t,drive)&&pulse==500);
 assert(!c.load(t+4000,drive));c.tick(t+4999,drive);assert(pulse==500);
 c.tick(t+5000,drive);assert(pulse==1000&&!c.active);
 assert(!c.load(t+5001,drive));assert(c.load(t+7000,drive));
 assert(c.close(t+7500,drive)&&pulse==1000);
 assert(c.load(t+15000,drive));c.tick(t+20000,fail);assert(c.fault);
 c.tick(t+20001,drive);assert(!c.active&&!c.fault&&pulse==1000);
 }}
