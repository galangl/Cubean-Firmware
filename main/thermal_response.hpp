#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace cubean {
struct CalibrationPlan {
    // These limits are included in both reviews, even if a phase finishes early.
    static constexpr uint32_t settle=300, observe=1200, compute=90,
                              defaultReview=300, extendedReview=900,
                              verify=420, cool=1200, defaultTotal=4200, maxTotal=4800;
    static constexpr uint32_t overhead=settle+observe+compute+defaultReview+verify+cool;
    static constexpr size_t capacity=maxTotal+1;
    uint32_t baselineSeconds=60, stepSeconds=600, maxSeconds=defaultTotal;
    float heat=30, fan=30, tempLimit=140, verifyTarget=90, band=2;
    uint32_t dwellSeconds=30;
    int kind=1;
    bool stune=false; // Optional calibration for PID_v1. Never a fourth controller.
    uint32_t review=defaultReview;
    // Only the local plan editor chooses a default. Requests must specify the
    // exact review duration that was displayed and confirmed by the operator.
    void syncReview(){
        review=stune&&maxSeconds>=overhead-defaultReview+extendedReview+stepSeconds
            ?extendedReview:defaultReview;
    }
    void selectMethod(bool tune,int controller){
        if(tune!=stune){
            if(tune&&maxSeconds==defaultTotal)maxSeconds=maxTotal;
            else if(!tune&&maxSeconds==maxTotal)maxSeconds=defaultTotal;
        }
        stune=tune;kind=tune?1:controller;syncReview();
    }
    // The pulse model assumes an equilibrium return temperature. A trend
    // of 0.15 C/min sustained over a 30-minute run would already add 4.5 C.
    // This is a pre-test screen, not a correction to any measured BT.
    static constexpr float stuneBaselineLimit=0.15f;
    unsigned maxHeat() const {return stune?80u:40u;}
    bool highStep() const {return stune&&heat>40;}
    // If high power ends early, spend the unused seconds observing decay.
    // This never lengthens the reviewed step + observation budget.
    uint32_t observeSeconds(uint32_t pulseMs) const {
        const uint32_t budgetMs=stepSeconds*1000;
        return observe+(highStep()&&pulseMs<budgetMs?(budgetMs-pulseMs)/1000:0);
    }
    float verifyLimit() const {return verifyTarget+(stune?band:10.f);}
    uint32_t minimum() const { return overhead-defaultReview+review+stepSeconds; }
    bool valid() const {
        auto whole=[](float v,int low,int high){return std::isfinite(v)&&v>=low&&v<=high&&std::floor(v)==v;};
        return (review==defaultReview||(stune&&review==extendedReview))&&
               baselineSeconds>=30&&baselineSeconds<=120&&stepSeconds>=180&&stepSeconds<=600&&
               maxSeconds>=minimum()&&maxSeconds<=maxTotal&&whole(heat,5,maxHeat())&&whole(fan,10,100)&&
               whole(tempLimit,100,220)&&whole(verifyTarget,80,int(tempLimit)-15)&&whole(band,1,3)&&
               dwellSeconds>=15&&dwellSeconds<=90&&kind>=0&&kind<=2&&(!stune||kind==1);
    }
};
enum class CalibrationState:uint8_t {Idle=0,Baseline=1,Step=2,Fit=3,Review=4,Verify=5,
                                    Cooling=6,Complete=7,Failed=8,Cancelled=9,Observe=10};
inline const char* calibrationStateName(CalibrationState state){
    static const char *const names[]={"idle","settling","heat_step","analysing","review_verification",
        "verifying","cooling","complete","failed","cancelled","heater_off"};
    return names[int(state)];
}
struct CalibrationSample {
    uint32_t ms;
    float bt;
    uint8_t heat,fan,stage,drum;
};
using Trace=std::vector<CalibrationSample>;
using Problems=std::vector<std::string>;
template<class... Args> inline void problem(Problems &out,const char *format,Args...args) {
    char line[144];
    std::snprintf(line,sizeof line,format,args...);
    out.emplace_back(line);
}

// Command timestamps are independent of telemetry. A valid experiment contains
// a single rectangular pulse; any other input, changed fan or drum is rejected.
struct Pulse {
    uint32_t on=0,off=0;
    uint8_t level=0;
    float duration() const {return (off-on)*.001f;}
};
struct Estimate {
    double loss=1e100;
    float gain=0,tau=0,delay=0;
    bool found() const {return loss<1e99;}
};
struct Moments {
    double xx=0,xy=0,yy=0,sum=0;
    unsigned count=0;
    void add(double x,double y){
        ++count;xx+=x*x;xy+=x*y;yy+=y*y;sum+=y;
    }
    double sse(double k) const {return std::max(0.,yy-2*k*xy+k*k*xx);}
    double rmse(double k) const {return count?std::sqrt(sse(k)/count):NAN;}
    double r2(double k) const {
        double var=count?yy-sum*sum/count:0;
        return var>1e-6?1-sse(k)/var:0;
    }
};
struct PulseResponse {
    float tau,delay,pulsePeak;
    PulseResponse(const Pulse &p,float t,float d):tau(t),delay(d),pulsePeak(p.level*(1-std::exp(-p.duration()/t))){}
    float at(const Pulse &p,uint32_t ms)const {
        float t=(ms-p.on)*.001f-delay;
        if(t<=0)return 0;
        float tail=t-p.duration();
        return tail>0 ? pulsePeak*std::exp(-tail/tau) : p.level*(1-std::exp(-t/tau));
    }
};

// Search all data and a reduced training set independently. Evaluate omitted
// late heating and final decay with the reduced fit, never the in-sample fit.
struct ResponseFit {
    static constexpr float minTau=15,maxTau=2400,maxDelay=60;
    Pulse pulse;
    size_t begin=0,end=0,index=0;
    uint32_t heldOn=0,heldOff=0;
    float baseline=0,coverage=0,offSpan=0,rise=0,peak=0,rmse=0,r2=0,onR2=0,onRmse=0,
          offRmse=0,predictOn=0,predictOff=0,tauChange=0,gainChange=0,delayChange=0;
    float offBias=NAN; // withheld samples only, prediction minus actual BT
    float errorLimit()const{return std::max(1.5f,.06f*rise);}
    Estimate full,train,seed;
    Moments all,training;
    unsigned trial=0,pass=0;
    float tau=0,delay=0;
    float onsetCandidate=0,onsetDelay=0;
    // A reading exactly on the switch can precede or follow the write.
    // Use its recorded output to disambiguate this one timestamp.
    bool duringHeat(const CalibrationSample &r)const {
        return r.ms<pulse.off||(r.ms==pulse.off&&r.heat!=0);
    }
    bool held(const CalibrationSample &r)const {return duringHeat(r)?r.ms>=heldOn:r.ms>=heldOff;}
    // A single exponential can fit a long decay well yet miss a short lag.
    // Look only at the start of the training pulse. A threshold crossing by
    // itself could just be a slow ramp that started as soon as heat came on.
    float measuredOnset(const Trace &trace,float sd)const {
        if(!(sd>=0&&sd<=1))return 0;
        const double noise=std::max(.15,3.*sd);
        constexpr unsigned needed=8;
        unsigned quiet=0,n=0;
        uint32_t prior=pulse.on;
        double crossing=0,sx=0,sy=0,sxx=0,sxy=0,syy=0;
        for(size_t i=begin;i<end;++i){
            const auto &r=trace[i];
            if(r.ms>=heldOn||r.ms-prior>2500)return 0;
            prior=r.ms;
            const double t=(r.ms-pulse.on)*.001,y=r.bt-baseline;
            if(!n){
                if(t>=maxDelay||y < -noise)return 0;
                if(y<=noise){++quiet;continue;}
                if(quiet<3)return 0;
                crossing=t;
            }
            // Reject an isolated spike or a return to the noise band.
            if(y<=noise)return 0;
            sx+=t;sy+=y;sxx+=t*t;sxy+=t*y;syy+=y*y;
            if(++n==needed){
                const double xx=n*sxx-sx*sx,xy=n*sxy-sx*sy,yy=n*syy-sy*sy;
                if(!(xx>0&&xy>0&&yy>0&&xy*xy>=.90*xx*yy))return 0;
                const double slope=xy/xx,intercept=(sx-sy/slope)/n;
                // Require a substantial rise whose extrapolation also shows
                // a lag. Retain the measured crossing for the model.
                if(slope*(t-crossing)<std::max(.5,2*noise)||
                   intercept<2||intercept>crossing)return 0;
                return float(crossing);
            }
        }
        return 0;
    }
    bool prepare(const Trace &trace,size_t first,const Pulse &input,float base,const CalibrationPlan &plan,Problems &why,float baselineSd=NAN){
        *this=ResponseFit{};
        begin=index=first;end=trace.size();pulse=input;baseline=base;
        if(begin>=end||!pulse.level||pulse.off<=pulse.on){
            problem(why,"Missing pulse: on %lu ms, off %lu ms, level %u%%; need two ordered edges and heat > 0",
                    (unsigned long)pulse.on,(unsigned long)pulse.off,unsigned(pulse.level));return false;
        }
        unsigned heating=0,decay=0,wrong=0;
        uint32_t prior=pulse.on,maxGap=0;
        peak=base;
        for(size_t i=begin;i<end;i++){
            const auto &r=trace[i];bool on=duringHeat(r);
            if(r.ms<pulse.on||(i>begin&&r.ms<=prior)||!std::isfinite(r.bt)||
               r.heat!=(on?pulse.level:0)||r.fan!=plan.fan||r.drum!=2||
               r.stage!=uint8_t(on?CalibrationState::Step:CalibrationState::Observe))++wrong;
            if(on)++heating;else ++decay;
            maxGap=std::max(maxGap,r.ms-prior);prior=r.ms;
            peak=std::max(peak,r.bt);
        }
        if(wrong)problem(why,"Invalid timestamps, heater or airflow: %u rows; require 0",wrong);
        if(pulse.level!=plan.heat)problem(why,"Pulse %u%%; reviewed %.0f%%",unsigned(pulse.level),plan.heat);
        if(maxGap>4000)problem(why,"Gap %.2f s; maximum 4 s",maxGap*.001);
        offSpan=prior>pulse.off?(prior-pulse.off)*.001f:0;
        if(heating<150)problem(why,"Heating samples %u; minimum 150",heating);
        if(pulse.duration()<150)problem(why,"Heating %.2f s; minimum 150 s",pulse.duration());
        if(heating<.8f*pulse.duration())problem(why,"Heating samples %u; need >= %.0f (80%%)",heating,std::ceil(.8f*pulse.duration()));
        const uint32_t requiredOff=plan.observeSeconds(pulse.off-pulse.on);
        if(offSpan<requiredOff-3)problem(why,"Heater-off %.1f s; need >= %u s",offSpan,unsigned(requiredOff-3));
        if(decay<.8f*requiredOff)problem(why,"Heater-off samples %u; need >= %u",decay,unsigned(.8f*requiredOff));
        if(!why.empty())return false;
        rise=trace[begin+heating-1].bt-base;
        heldOn=pulse.on+(pulse.off-pulse.on)*8/10;
        heldOff=pulse.off+(prior-pulse.off)*7/10;
        if(plan.stune)onsetCandidate=measuredOnset(trace,baselineSd);
        return true;
    }
    static void consider(Estimate &best,const Moments &m,float t,float d){
        if(m.xx<=1e-8)return;
        const double gain=m.xy/m.xx;
        const double loss=m.sse(gain);
        if(loss<best.loss)best={loss,float(gain),t,d};
    }
    // At most 512 samples per control tick. First a logarithmic grid, then a
    // separate fine grid around each solution. Delays include both endpoints.
    bool advance(const Trace &trace){
        if(pass>=3)return true;
        const unsigned delays=onsetDelay>0?1:(pass==0?16:9);
        if(index==begin){
            if(pass==0){
                tau=trial/delays==48?maxTau:minTau*std::pow(maxTau/minTau,float(trial/delays)/48);
                delay=onsetDelay>0?onsetDelay:4*(trial%16);
            }else{
                tau=std::clamp(seed.tau*(1.f+.015f*(int(trial/delays)-8)),minTau,maxTau);
                delay=onsetDelay>0?onsetDelay:std::clamp(seed.delay+float(int(trial%9)-4),0.f,maxDelay);
            }
        }
        PulseResponse response(pulse,tau,delay);
        const auto stop=std::min(index+512,end);
        for(;index<stop;index++){
            const auto &r=trace[index];
            float x=response.at(pulse,r.ms),y=r.bt-baseline;
            all.add(x,y);if(!held(r))training.add(x,y);
        }
        if(index<end)return false;
        if(pass!=2)consider(full,all,tau,delay);
        if(pass!=1)consider(train,training,tau,delay);
        index=begin;all=training={};
        if(++trial==(pass==0?49:17)*delays){
            ++pass;trial=0;seed=pass==1?full:train;
            // Only recover two lower-bound delays with independent evidence.
            // Recompute both gains and time constants from scratch. Keep the
            // same held-out data, per-tick work limit, deadline and assessment.
            auto zeroDelay=[](const Estimate &e){
                return e.found()&&e.delay==0&&e.tau>minTau&&e.tau<maxTau&&e.gain>0&&e.gain<30;
            };
            if(pass==3&&onsetDelay==0&&onsetCandidate>0&&zeroDelay(full)&&zeroDelay(train)){
                onsetDelay=onsetCandidate;
                full=train=seed={};pass=0;
            }
        }
        return pass==3;
    }
    void assess(const Trace &trace,const CalibrationPlan &plan,Problems &why){
        if(rise<15)problem(why,"Rise %.2f C; need >= 15 C",rise);
        if(baseline+rise<plan.verifyTarget+3)problem(why,"End heat BT %.2f C; need >= %.2f C",baseline+rise,plan.verifyTarget+3);
        for(auto *e:{&full,&train}){
            const char *id=e==&full?"Full":"Training";
            if(!e->found()){problem(why,"%s: 0 finite estimates; need 1",id);continue;}
            if(!(e->gain>0&&e->gain<30))problem(why,"%s gain %.5f; require 0 < K < 30",id,e->gain);
            if(!(e->delay>0&&e->delay<maxDelay))problem(why,"%s delay %.1f s; require 0 < delay < 60",id,e->delay);
            if(!(e->tau>minTau&&e->tau<maxTau))problem(why,"%s tau %.2f s; require 15 < tau < 2400",id,e->tau);
        }
        if(!full.found()||!train.found())return;
        coverage=(trace[end-1].ms-pulse.on)*.001f-full.delay;
        if(coverage<1.5f*full.tau)problem(why,"Elapsed coverage %.2f s; need >= %.2f s (1.5 tau)",coverage,1.5*full.tau);
        if(offSpan-full.delay<.5f*full.tau)problem(why,"Off after delay %.2f s; need >= %.2f s",offSpan-full.delay,.5*full.tau);
        Moments complete,hot,cold,unseenOn,unseenOff;
        double signedOffError=0;
        PulseResponse fitted(pulse,full.tau,full.delay),predicted(pulse,train.tau,train.delay);
        for(size_t i=begin;i<end;i++){
            const auto &r=trace[i];const bool on=duringHeat(r);
            const float y=r.bt-baseline,x=fitted.at(pulse,r.ms);
            complete.add(x,y);(on?hot:cold).add(x,y);
            if(held(r)){
                const float z=predicted.at(pulse,r.ms);
                (on?unseenOn:unseenOff).add(z,y);
                if(!on)signedOffError+=double(train.gain)*z-y;
            }
        }
        r2=complete.r2(full.gain);rmse=complete.rmse(full.gain);
        onR2=hot.r2(full.gain);onRmse=hot.rmse(full.gain);offRmse=cold.rmse(full.gain);
        predictOn=unseenOn.rmse(train.gain);predictOff=unseenOff.rmse(train.gain);
        if(unseenOff.count)offBias=float(signedOffError/unseenOff.count);
        if(r2<.97f)problem(why,"Combined R2 %.6f; need >= 0.97",r2);
        if(onR2<.97f)problem(why,"Heating R2 %.6f; need >= 0.97",onR2);
        const double limit=errorLimit();
        auto check=[&](const char *id,float value,double max,const char *unit){
            if(!std::isfinite(value)||value>max)problem(why,"%s %.4f %s; maximum %.4f %s",id,value,unit,max,unit);
        };
        check("Combined RMSE",rmse,limit,"C");check("Heating RMSE",onRmse,limit,"C");
        check("Heater-off RMSE",offRmse,limit,"C");
        check("Held-out heating RMSE",predictOn,limit,"C");check("Held-out off RMSE",predictOff,limit,"C");
        tauChange=100*std::fabs(train.tau-full.tau)/full.tau;
        gainChange=100*std::fabs(train.gain-full.gain)/std::max(.00001f,std::fabs(full.gain));
        delayChange=std::fabs(train.delay-full.delay);
        check("Tau sensitivity",tauChange,20,"%");check("Gain sensitivity",gainChange,15,"%");
        check("Delay sensitivity",delayChange,8,"s");
    }
};
} // namespace cubean
