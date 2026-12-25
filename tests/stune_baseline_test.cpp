#include "../main/core.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

using namespace cubean;
using S=CalibrationState;
constexpr uint64_t epoch=50000;

static auto start(unsigned window=60, unsigned heat=30, bool stune=true) {
    auto c=std::make_unique<Core>();
    c->temp=25; c->lastRx=epoch; c->pidMax=80;
    CalibrationPlan p;
    p.baselineSeconds=window; p.heat=heat; p.stune=stune;
    assert(c->assist.calibrate(*c,p,epoch).empty());
    return c;
}
static void sample(Core& c,unsigned ms,double bt) {
    c.temp=bt; c.lastRx=epoch+ms; c.tick(c.lastRx);
}
static void noHeat(const Core& c) {
    auto& a=c.assist;
    assert(!c.heat&&!c.pid&&!a.pulse.on&&!a.pulse.level);
    assert(!a.candidateReady&&!a.canSave()&&!a.temporaryGains&&!a.saved.hasActive);
}
int main() {
    for(unsigned window:{30,60,120}){
        for(float rate:{-.22f,.22f,-.10f,.10f}){
            auto c=start(window,60);
            for(unsigned s=0;s<=window;s++){
                noHeat(*c);
                unsigned ms=s*1000+((s*13)%31)*10;
                sample(*c,ms,31+rate*ms/60000.);
            }
            auto& a=c->assist;
            assert(std::fabs(a.signedBaselineCMin-rate)<.0001);
            if(std::fabs(rate)>.15){
                noHeat(*c);
                assert(a.calState==S::Baseline&&a.baselineMoving());
            }else assert(c->heat==60&&a.pulse.level==60&&a.calState==S::Step);
        }
    }
    // A recently used, empty drum is steadily cooling. FC10 accepted the
    // first 60 s because the fitted change across the window was < 1 C.
    auto warm=start(60,60);
    for(unsigned s=0;s<=300;s++){
        sample(*warm,s*1000,16.2+27.5*std::exp(-double(s)/2010.0));
        noHeat(*warm);
        if(s==60){
            assert(warm->assist.baselineSlope<1&&warm->assist.baselineSd<1);
            assert(warm->assist.signedBaselineCMin<-.7);
        }
    }
    auto& a=warm->assist;
    assert(a.calState==S::Failed&&!a.failures.empty());
    assert(warm->notice.find("C/min")!=std::string::npos);
    assert(warm->cooling&&warm->fan==100&&warm->drum==2);
    assert(a.elapsedMs(epoch+900000)==300000&&!a.fitEvaluated);
    assert(!a.verify(*warm,warm->lastRx,a.runId).empty()&&!a.saveCandidate(*warm).empty());
    // A missing bucket discards a stale slope. A new, flat window recovers
    // within the original settling deadline and uses the reviewed value.
    auto resumed=start();
    for(unsigned s=0;s<=60;s++)sample(*resumed,1000*s,30-.01*s);
    assert(resumed->assist.baselineMoving());
    for(unsigned s=62;s<=122;s++){
        noHeat(*resumed);
        sample(*resumed,1000*s,29.4+.04*std::sin(s*1.1));
        if(s<122)assert(!std::isfinite(resumed->assist.signedBaselineCMin));
    }
    assert(resumed->heat==30&&resumed->assist.pulse.on==122000);
    assert(resumed->assist.calPlan.heat==30&&resumed->assist.pulse.level==30);
    auto ordinary=start(60,30,false);
    for(unsigned s=0;s<=60;s++)sample(*ordinary,1000*s,30-.01*s);
    assert(ordinary->heat==30&&ordinary->assist.calState==S::Step);

    // A bad tail with a perfectly flat start must still fail the original
    // held-out gate. Changing the withheld BT cannot change the training fit.
    float previousGain=0;
    for(int sign:{-1,1}){
        auto c=start();
        for(unsigned s=0;s<=60;s++)sample(*c,s*1000,25);
        auto& test=c->assist;
        for(unsigned t=1;t<=1800;t++){
            double delta=std::max(0.,double(t)-12.);
            double bt=25+120*(1-std::exp(-std::min(delta,600.)/600))*std::exp(-std::max(0.,delta-600.)/600);
            if(t>=1440)bt+=sign*8.;
            sample(*c,(t+60)*1000,bt);
        }
        assert(test.calState==S::Fit);
        for(unsigned i=1;i<=9000&&test.calState==S::Fit;++i)sample(*c,1860000+i*10,c->temp);
        assert(test.fitEvaluated&&!test.modelSupported&&test.calState==S::Failed);
        assert(test.fit.predictOff>test.fit.errorLimit()&&test.fit.predictOn<1);
        assert(std::fabs(test.fit.offBias+sign*8)<1);
        if(previousGain)assert(previousGain==test.fit.train.gain);
        previousGain=test.fit.train.gain;
        assert(!c->heat&&c->cooling&&!test.stune.ready&&!test.candidateReady&&!test.canSave());
    }
    std::cout<<"PASS sTune baseline rate, deadline, recovery, commanded pulse, held-out bias and rejection\n";
}
