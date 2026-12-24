#pragma once
#include "thermal_response.hpp"

namespace cubean {
struct HoldPreview {
    float peak=0;
    bool held=false;
};

// Offline FOPDT simulation of PID_v1 (P on error, D=0). Use the independent
// full heating + cooling fit, never sTune's extrapolated model. No outputs,
// device clock or PID state are touched. A prediction can veto a test only.
inline HoldPreview previewHold(const CalibrationPlan& p,const Estimate& plant,
                               float baseline,float start,float periodMs,float slew,
                               float kp,float ki) {
    HoldPreview out{start,false};
    if(!(plant.delay>0&&plant.delay<ResponseFit::maxDelay&&plant.tau>0&&
         plant.gain>0&&periodMs>=500&&periodMs<=2000&&slew>0&&
         kp>0&&ki>0&&std::isfinite(start)))return out;
    // 60 s maximum lag at a minimum 0.5 s period, plus two boundary commands.
    std::array<uint8_t,122> history{};
    const float dt=periodMs*.001f;
    const unsigned lag=unsigned(plant.delay/dt);
    const float fraction=std::clamp(plant.delay-lag*dt,0.f,dt);
    const float first=1.f-std::exp(-fraction/plant.tau);
    const float second=1.f-std::exp(-(dt-fraction)/plant.tau);
    float bt=start,integral=0,command=0;
    unsigned bandSince=0;
    for(unsigned k=1;k*periodMs<p.verify*1000;k++){
        // Split at a delayed command change inside the sample period.
        const auto at=[&](unsigned ago){return history[(k+history.size()-ago)%history.size()];};
        bt+=(baseline+plant.gain*at(lag+2)-bt)*first;
        out.peak=std::max(out.peak,bt);
        bt+=(baseline+plant.gain*at(lag+1)-bt)*second;
        out.peak=std::max(out.peak,bt);
        if(!std::isfinite(bt))return out;
        const float error=p.verifyTarget-bt;
        if(std::fabs(error)>p.band)bandSince=0;
        else if(!bandSince)bandSince=k;
        else if((k-bandSince)*periodMs>=p.dwellSeconds*1000){out.held=true;break;}
        integral=std::clamp(integral+ki*dt*error,0.f,p.heat);
        command=std::clamp(kp*error+integral,std::max(0.f,command-slew*dt),
                          std::min(p.heat,command+slew*dt));
        history[k%history.size()]=uint8_t(command);
    }
    return out;
}
} // namespace cubean
