#include "core.hpp"
#include <cassert>
using namespace cubean;
int main(){
 static Core c;
 auto &g=c.beanDoor;g.enabled=true;
 assert(!c.mark(Charge,100));
 door::Packet p;p.kind=door::Report;p.ticket=42;
 g.status(p,200);
 assert(!c.mark(Charge,210));
 door::Packet req;
 assert(g.request(door::Lock,220,req));
 assert(door::valid(req,42,699)&&!door::valid(req,42,700));
 assert(!door::valid(req,43,10));
 assert(!g.request(door::Release,221,req));
 p.ack=42;p.position=door::Lock;p.ticket=43;g.status(p,300);
 assert(!g.waiting&&!g.canCharge(310));
 g.confirmed=true;assert(g.canCharge(310)&&!g.canCharge(750));
 assert(c.command("MARK;CHARGE",Source::Local,310).empty()&&c.running&&!g.confirmed);
 assert(!c.command("MARK;CHARGE",Source::Local,311).empty());
 assert(c.command("MARK;DROP",Source::Local,400).empty());
 assert(c.releaseAt==400&&c.cooling&&!c.heat&&!c.running);
 c.releaseAt=0;
 assert(!c.command("MARK;DROP",Source::Local,401).empty()&&!c.releaseAt);
 g.confirmed=true;g.tick(800);assert(!g.confirmed);
 c.temp=100;c.lastRx=899;c.running=true;c.events[Drop]=-1;
 assert(c.command("MARK;DROP",Source::Web,900).empty());
 assert(c.cooling&&g.missed&&!c.releaseAt);
 g.status(p,1100);assert(!c.releaseAt&&!g.canCharge(1100));
 assert(g.request(door::Release,1110,req));
 g.tick(1700);assert(g.missed&&!g.waiting&&!g.confirmed);
}
