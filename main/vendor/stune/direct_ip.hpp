#pragma once
// sTune 2.4.0 (MIT), Copyright (c) 2022 Dlloydev. See LICENSE.
// Port of directIP, sTan and NoOvershoot_PI from Dlloydev/sTune at
// 94147e1a91036672667f186089614b0db9c525ed. Replay measured timestamps
// after pulse validation. No clock, GPIO, PWM, shared state or allocation.
#include "../../thermal_response.hpp"

namespace cubean {
struct STuneResult {
    bool ready=false;
    float baselineKp=0,baselineKi=0,kp=0,ki=0,delay=0,tau=0,gain=0,seconds=0;
};

// Input: one validated heat step (0 to pulse.level percent), nominally 1 Hz.
// Match sTune's sliding tangent and 1/16 confirmation window. The original
// method uses a fixed sample period. Use actual elapsed time across the
// tangent here, and stop on ambiguous sampling instead of filling gaps.
inline bool stuneDirectIP(const Trace& trace,const ResponseFit& fit,
                          const CalibrationPlan& plan,float baselineSd,
                          STuneResult& result,Problems& why) {
    const auto& pulse=fit.pulse;
    const unsigned window=plan.stepSeconds*6/100, confirm=plan.stepSeconds/16;
    if(!plan.valid()||!plan.stune||fit.begin>=fit.end||fit.end>trace.size()||
       !pulse.level||pulse.off<=pulse.on||!std::isfinite(fit.baseline)||
       !std::isfinite(baselineSd)||baselineSd<0){
        why.emplace_back("sTune needs a validated, fixed-power heating step");
        return false;
    }
    const float base=fit.baseline;
    constexpr float epsilon=.0001f;
    float last=base,resolution=INFINITY,td=0,best=0;
    unsigned sincePeak=0;
    double sum=double(base)*window;
    uint32_t prior=pulse.on;
    for(size_t i=fit.begin;i<fit.end&&fit.duringHeat(trace[i]);++i) {
        const auto& r=trace[i];
        if(r.ms<prior||r.ms-prior>2500||!std::isfinite(r.bt)){
            why.emplace_back("sTune requires fresh, ordered heating samples");
            return false;
        }
        prior=r.ms;
        const unsigned count=unsigned(i-fit.begin+1);
        sum+=double(r.bt)-(count>window?trace[i-window].bt:base);
        const float avg=float(sum/window);
        const float delta=std::fabs(r.bt-last);
        last=r.bt;
        if(delta>epsilon)resolution=std::min(resolution,delta);
        const float elapsed=(r.ms-pulse.on)*.001f;
        // Reject apparent dead time from sensor noise around a stable mean.
        const float noise=std::max(.05f,2.f*baselineSd);
        if(!td&&avg-base>std::max(noise,resolution)+epsilon)td=elapsed;
        if(!td||count<window)continue;
        const auto& tail=trace[i+1-window];
        const float span=(r.ms-tail.ms)*.001f;
        if(span<.8f*(window-1)||span>1.2f*(window-1)){
            why.emplace_back("sTune tangent window has irregular timestamps");
            return false;
        }
        // Express the moving tangent in C per nominal window for comparison.
        const float tangent=(avg-tail.bt)*(window-1)/span;
        if(tangent>best+epsilon){best=tangent;sincePeak=0;}
        if(tangent<=epsilon){sincePeak=0;continue;}
        if(++sincePeak<confirm||best<noise*2||avg-base<5.f)continue;
        if(tangent>=.99f*best)continue; // still rising at essentially the same rate
        const float rise=avg-base+4.3004f*best;
        const float tau=rise/best*(window-1)-td;
        const float gain=rise/pulse.level;
        if(!(td>0&&td<ResponseFit::maxDelay&&tau>ResponseFit::minTau&&
             tau<ResponseFit::maxTau&&gain>0&&gain<30&&std::isfinite(gain))){
            why.emplace_back("sTune delay, time constant or gain outside model limits");
            return false;
        }
        // Equal numeric input and output spans retain C/% for process gain.
        // PID_v1::SetTunings accepts Ki per second and scales it internally.
        const float kp=(.35f/gain)*(tau/td),ki=1.f/(1.2f*tau);
        if(!(kp>0&&kp<=100&&ki>0&&ki<=100)){
            why.emplace_back("sTune PI gains outside controller limits");
            return false;
        }
        result.kp=kp;result.ki=ki;result.gain=gain;
        result.tau=tau;result.delay=td;result.seconds=elapsed;
        result.ready=true;
        return true;
    }
    why.emplace_back("sTune found no clear inflection in the heating step");
    return false;
}
} // namespace cubean
