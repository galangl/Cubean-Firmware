#pragma once
#include "crack_monitor.hpp"
#include "crack_history.hpp"

namespace crack {
// Evidence strength, not a probability. The reference and score have no
// path into the detector, controller, profile, development clock or outputs.
struct Gauge {
    int percent=-1,eta=-1,pops=0;
    Target reference{};
    const char* stage="Off";
    const char* timing="FC off";
};
inline Gauge gauge(const Panel& mic,const cubean::Core& c,uint64_t now,bool audioReady,
                   const History& past=history){
    Gauge g;
    if(!mic.enabled)return g;
    if(c.events[cubean::FCs]>=0){
        g.percent=100;g.stage="FC marked";g.timing="Marked";return g;
    }
    if(!c.running){g.stage="Idle";g.timing="Awaiting roast";return g;}
    if(c.fault||c.cooling||c.maintenance||c.assist.calBusy()||c.events[cubean::Drop]>=0){
        g.stage="Paused";g.timing="Paused";return g;
    }
    if(!c.fresh(now)){g.stage="Waiting for BT";g.timing="No live BT";return g;}
    if(mic.suggested(c,now)){
        g.percent=mic.reading.agreement?100:90;
        g.pops=mic.reading.heard();
        g.reference=past.estimate(c);
        g.stage=mic.reading.agreement?"Both paths agree":"Possible FC";
        g.timing="Confirm FC";return g;
    }
    if(c.elapsed(now)<minRoastSec || c.temp<140){
        g.percent=0;g.stage="Monitoring";g.timing="Too early";return g;
    }
    g.reference=past.estimate(c);
    const auto& ref=g.reference;
    const auto& r=mic.reading;
    const bool live=mic.session==c.session && r.updated && now>=r.updated && now-r.updated<1000;
    const bool rising=std::isfinite(c.ror)&&c.ror>=1.f&&c.ror<=40.f;
    const bool listen=window(c,now);
    int heat=0;
    if(!ref.count)g.timing="No match yet";
    else if(ref.spread)g.timing="Wide spread";
    else if(!rising)g.timing="Waiting for RoR";
    else{
        float gap=ref.bt-c.temp;
        const float seconds=gap*60.f/c.ror;
        // Outside the last few minutes extrapolating the current slope is
        // unreliable. Once the median is reached do not count below zero.
        if(gap<=0)g.timing="At typical BT";
        else if(seconds>240 || gap>35)g.timing="Too early";
        else {g.eta=std::max(5,int(std::lround(seconds/5))*5);g.timing="Estimated";}
        float near=std::clamp(1.f-gap/35.f,0.f,1.f);
        float soon=std::clamp(1.f-seconds/240.f,0.f,1.f);
        heat=int(std::lround(near*(25+15*soon)));
    }
    g.percent=heat;
    g.stage=heat>=25?"Approaching":"Monitoring";
    if(mic.error||!audioReady){g.stage="Mic unavailable";return g;}
    if(!listen)return g;
    if(!live||!r.ready||r.silent||r.clipped){
        g.stage=live&&r.silent?"Mic quiet":live&&r.clipped?"Mic clipping":"Settling";
        return g;
    }
    if(!r.pops || !r.lastPop || now<r.lastPop || now-r.lastPop>=groupMs)return g;
    // Near-periodic triples rejected by the detector cannot fill the meter.
    // Hold a hit briefly, then let its contribution expire with the cluster.
    const float age=float(now-r.lastPop);
    float weight=std::clamp((groupMs-age)/8000.f,0.f,1.f);
    // On a machine that already knocks, count toward the larger cluster.
    g.pops=std::clamp(r.pops*3/std::max(3,r.needed),0,2);
    if(!g.pops){g.stage="Machine knocks";return g;}
    const int peak=(g.pops>=2?65:45)+heat/2+std::clamp(r.contrast,0,5);
    g.percent=heat+int(std::lround((peak-heat)*weight));
    if(g.percent>=45)g.stage=g.pops>=2?"Multiple pops":"Possible pop";
    return g;
}
} // namespace crack
