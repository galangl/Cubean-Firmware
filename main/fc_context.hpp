#pragma once
#include "crack_gauge.hpp"
#include "fc_pressure.hpp"

namespace crack {
// Interpretation of live roast conditions, never an event source. Audio
// readings are frozen when a prompt appears. Thermal values remain live.
struct Context {
    const char* support="collecting";
    bool valid=false, hasAudio=false, settling=false;
    int pops=0, required=0, sinceDry=-1, driveAge=-1;
    float rorChange=NAN;
};
inline Context context(const Panel& mic,const cubean::Core& c,uint64_t now,
                       bool audioReady,const Target& ref){
    Context x;
    if(!mic.enabled || mic.session!=c.session || !window(c,now))return x;
    x.valid=true;
    const uint32_t sec=c.elapsed(now);
    const auto dry=c.events[cubean::Dry];
    if(dry>=0 && uint32_t(dry)<=sec)x.sinceDry=int(sec)-dry;
    // Compare equal-length RoR windows. Avoid an index-based approximation
    // on a trace with missing seconds, or any read across a session boundary.
    if(sec>=15 && std::isfinite(c.ror)){
        for(size_t i=c.count;i>0 && c.count-i<20;--i){
            const auto& s=c.samples[i-1];
            if(s.sec<sec-15)break;
            if(s.sec==sec-15 && std::isfinite(s.ror)){x.rorChange=c.ror-s.ror;break;}
        }
    }
    const auto& r=mic.reading;
    const bool pending=mic.suggested(c,now);
    if(mic.driveChanged && now>=mic.driveChanged && mic.driveChanged>=c.started){
        x.driveAge=int(now-mic.driveChanged);
        x.settling=x.driveAge<int(settleMs);
    }
    x.hasAudio=audioReady && !mic.error && r.updated && now>=r.updated &&
               (pending || now-r.updated<1000);
    if(x.hasAudio){
        x.pops=pending?r.heard():(r.lastPop && now>=r.lastPop && now-r.lastPop<groupMs?r.pops:0);
        x.required=pending?r.heard():r.needed;
    }
    if(!x.pops)return x;
    if(r.clipped || r.silent)x.support="check_mic";
    else if(x.settling)x.support="drive_change";
    else if(!r.ready && !pending)x.support="collecting";
    else if(!std::isfinite(c.ror) || c.ror<1 || c.ror>40)x.support="unstable_ror";
    else if(ref.general || ref.count<3 || !ref.bt || ref.spread || !(c.weight>0))
        x.support="audio_only";
    else if(ref.bt-c.temp>4)x.support="early_for_history";
    else if(c.temp-ref.bt>4)x.support="above_typical";
    else x.support="near_typical";
    return x;
}
inline const char* summary(const char* support){
    if(!std::strcmp(support,"near_typical"))return "Near your usual FC temperature";
    if(!std::strcmp(support,"early_for_history"))return "Below your usual FC temperature";
    if(!std::strcmp(support,"above_typical"))return "Above your usual FC temperature";
    if(!std::strcmp(support,"drive_change"))return "Recent fan, drum or filter change";
    if(!std::strcmp(support,"check_mic"))return "Check microphone level";
    if(!std::strcmp(support,"unstable_ror"))return "RoR outside estimate range";
    if(!std::strcmp(support,"audio_only"))return "Audio only";
    return "Check by ear";
}
}
