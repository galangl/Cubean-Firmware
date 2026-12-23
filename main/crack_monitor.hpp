#pragma once
#include "crack_detector.hpp"
#include "fc_spectral.hpp"
#include "core.hpp"
#include "fc_learning.hpp"
#include <atomic>

namespace crack {

// UI and audio worker exchange small snapshots under coreMutex. The touch
// callback only posts a counter; no control task waits for microphone I/O.
inline std::atomic<uint32_t> touches{0};

enum class Mode { Idle, Check, Roast };
struct Request {
    Mode mode=Mode::Idle;
    uint32_t session=0, revision=0;
    uint64_t origin=0;
    bool eligible=true;
    int level=1;
    bool operator==(const Request& r) const {
        return mode==r.mode && session==r.session && revision==r.revision && origin==r.origin;
    }
};

struct Reading {
    bool agreement=false, sparseAlert=false, rawOnly=false;
    Trial trial{};
    uint64_t updated=0;
    uint64_t lastPop=0;
    int contrast=0;
    uint32_t first=0, alert=0;
    int pops=0, level=-96;
    bool ready=false, clipped=false, silent=false;
};

inline bool canCheck(const cubean::Core& c) {
    return c.canIdle() && !c.maintenance && !c.pid && !c.armed && !c.preheating;
}

inline bool window(const cubean::Core& c,uint64_t now,bool review=false) {
    return c.running && (review || c.events[cubean::FCs]<0) && c.events[cubean::Drop]<0 &&
           !c.fault && !c.maintenance && !c.cooling && !c.assist.calBusy() &&
           c.elapsed(now)>=minRoastSec && c.fresh(now) && c.temp>=listenC;
}

struct Panel {
    Trial batch{};
    int level=1;
    bool excluded=false;
    void reject(){
        for(int i=0;i<3;i++)if(batch.at[i])batch.rejected|=1u<<i;
        clear();
    }
    void finish(){
        if(!excluded && (batch.mark||batch.rejected)){
            book.add(batch);
            dirty=true;
        }
        batch={};
    }
    bool enabled=false;
    bool trackingDrive=false;
    uint8_t fan=0, drum=0, filter=0;
    uint64_t checkUntil=0;
    uint32_t revision=0, session=0;
    Reading reading{};
    int error=0;
    void clear() {
        ++revision; reading={}; checkUntil=0; error=0; trackingDrive=false;
    }
    void toggle() { clear(); enabled=!enabled; }
    void check(const cubean::Core& c,uint64_t now) {
        bool stop=checking(c,now);
        session=c.session;
        clear();
        if(!stop && canCheck(c)) checkUntil=now+10000;
    }
    bool checking(const cubean::Core& c,uint64_t now) const {
        return now<checkUntil && canCheck(c);
    }
    bool suggested(const cubean::Core& c,uint64_t now) const {
        return enabled && session==c.session && reading.alert && window(c,now);
    }
    Request request(const cubean::Core& c,uint64_t now,bool review=false) {
        if(session!=c.session) { clear(); session=c.session; batch={}; excluded=false; level=book.choose(); }
        if(checkUntil && !checking(c,now)) { checkUntil=0; ++revision; reading={}; }
        if(error) return {};
        if(checking(c,now)) return {Mode::Check,session,revision,checkUntil-10000};
        const bool eligible=window(c,now,review);
        const bool baseline=c.running && c.events[cubean::FCs]<0 && c.events[cubean::Drop]<0 &&
            !c.fault && !c.maintenance && !c.cooling && !c.assist.calBusy() && c.fresh(now) && c.elapsed(now)>=15;
        if(!enabled || (!eligible && !baseline) || reading.alert) {
            trackingDrive=false;
            return {};
        }
        // A fan step or drum/filter change can sound like a crack. Invalidate
        // even an in-flight block and settle again at the new noise level.
        // Accumulate small fan changes so a one-point trim doesn't continually
        // restart detection. This also covers commands from HiBean and ARC.
        if(!trackingDrive || std::abs(int(c.fan)-fan)>=5 || drum!=c.drum || filter!=c.filter) {
            trackingDrive=true;
            ++revision; reading={};
            fan=c.fan; drum=c.drum; filter=c.filter;
        }
        return {Mode::Roast,session,revision,c.started,eligible,level};
    }
    void publish(const Request& req, const Reading& data, int err,
                 const cubean::Core& c, uint64_t now,bool review=false) {
        if(req.mode==Mode::Idle || !(req==request(c,now,review))) return;
        if(err) { error=err; checkUntil=0; reading={}; }
        else if(req.mode==Mode::Check || req.eligible==window(c,now,review)){
            reading=data;
            if(req.mode==Mode::Roast && req.eligible && c.events[cubean::FCs]<0){
                for(int i=0;i<3;i++)if(!batch.at[i])batch.at[i]=data.trial.at[i];
            }
        }
    }
};
inline Panel panel;

// A burst of queued DMA frames can arrive in a single tick. Timestamp
// events from the PCM clock within a continuous run, not from read calls.
// Secondary advisory for sparse onset. Require two isolated, broadband
// peaks on the same uninterrupted stream, including one strong high band.
// No link to heat, event marking, stored examples, or a particular roast time.
struct SparsePair {
    uint32_t previous=0;
    bool strong=false;
    uint32_t hear(uint32_t now,const Detector& detector){
        std::array<int8_t,7> f{};
        if(!detector.describe(f) || f[0]<6 || f[1]<7 || f[2]<-6 || f[2]>4 ||
           f[4]<6 || f[5]<3 || f[6]<6) return 0;
        const auto at=now-Detector::delayMs;
        if(previous && at-previous<350) return 0;
        const bool clearHigh=f[1]>=10;
        const uint32_t first=previous && at-previous<=groupMs && (strong||clearHigh)?previous:0;
        previous=at; strong=clearHigh;
        return first;
    }
};
// Only the raw path can publish an alert. The filtered path must match
// both the first pop and the decision, not just a high energy frame.
class Corroboration {
    LightSpectrum spectrum;
    Detector filtered,offset;
    SparsePair pair{};
    Evidence recent{};
    int16_t delayed[frames+64]{},half[frames]{};
    bool ready=false;
    static bool near(uint32_t a,uint32_t b){return a && b && (a>b?a-b:b-a)<=100;}
public:
    void reset(){
        spectrum.reset(); filtered.reset(); offset.reset(); pair={}; recent={};ready=false;
        std::fill_n(delayed,64,0);
    }
    bool process(const int16_t* stereo,uint32_t t,int level,const Evidence& raw){
        // Pad the FFT latency to three whole detector frames (12 ms).
        spectrum.process(stereo,delayed+64);
        filtered.frame(delayed);
        const auto at=t-12;
        uint32_t first=0;
        if(ready){
            std::copy_n(delayed,frames/2,half+frames/2);
            offset.frame(half);
            if(level<2)first=pair.hear(at-2,offset);
        }
        std::copy_n(delayed+frames/2,frames/2,half);
        std::copy_n(delayed+frames,64,delayed);
        ready=true;
        if(!first && level<2)first=pair.hear(at,filtered);
        if(recent.alert && at>recent.alert+100)recent={};
        recent.hear(at,filtered.hit[level]);
        if(first && !recent.alert){recent.first=first;recent.alert=at;}
        return near(raw.first,recent.first) && near(raw.alert,recent.alert);
    }
};
class Stream {
    Corroboration support;
    bool bypass=false;
    unsigned slow=0;
    SparsePair sparse{};
    // Same 4 ms analysis, also shifted by 2 ms. Only the advisory uses
    // this second pass. Both offsets share the same echo exclusion.
    Detector staggered{};
    int16_t stagger[frames]{};
    bool halfReady=false;
    void resetSparse(){support.reset();sparse={};staggered.reset();halfReady=false;}
    Detector detector;
    Evidence tracks[3]{};
    bool armed=false;
    uint32_t startGate=0;
    Request running;
    uint64_t resume=0, lastRead=0, nextMeter=0, holdUntil=0;
    uint32_t finger=0, time=0;
    int peak=0, silence=0;
    bool clipping=false;
public:
    Reading value;
    // Bound DSP cost on slower boards; always retain unfiltered detection.
    void accountCost(uint32_t us){
        if(!armed || bypass)return;
        if(us>3400)slow+=2;else if(slow) --slow;
        if(slow>=12){bypass=true;value.rawOnly=true;value.agreement=false;}
    }
    void interrupt() {
        armed=false; running={}; resetSparse(); for(auto& e:tracks){e={};} value.trial={}; detector.reset(); value={};
        peak=silence=0; clipping=false; time=0; holdUntil=0;
    }

    // Interleaved left mic + right DAC reference on this BSP. Reject
    // stale DMA after a pause, touch vibrations, queued speaker echoes
    // and gaps. A click cannot be corroborated across one of these gaps.
    bool input(const Request& req, uint64_t now, uint32_t touch, const int16_t* samples) {
        if(req.mode==Mode::Idle) { interrupt(); return false; }
        if(!(req==running) || finger!=touch || now<lastRead || now-lastRead>150) {
            if(req.session!=running.session){bypass=false;slow=0;}
            interrupt();
            running=req; finger=touch; resume=now+350; nextMeter=resume+200;
        }
        lastRead=now;
        if(now<resume || now<req.origin) return false;
        if(time==0) time=uint32_t(now-req.origin);
        else time+=frameMs;
        if(armed!=req.eligible){
            armed=req.eligible; startGate=time+Detector::delayMs;
            resetSparse(); for(auto& e:tracks)e={};
            value={}; holdUntil=0;
        }
        detector.frame(samples,2);
        bool pop=detector.hit[req.level];
        peak=std::max(peak,detector.peak);
        clipping|=detector.peak>=32760;
        if(silence>=125 && detector.peak>=8) { detector.reset(); pop=false; }
        silence=detector.peak<8?silence+1:0;
        if(silence>=125) {
            resetSparse(); for(auto& e:tracks){e={};} value.trial={}; holdUntil=0;
            if(silence==125) detector.reset();
            value.agreement=false;value.sparseAlert=false;
        }
        auto& evidence=tracks[req.level];
        if(req.mode==Mode::Roast && armed && time>=startGate && pop){value.lastPop=now;value.contrast=detector.contrast;}
        if(req.mode==Mode::Roast && armed && time>=startGate){
            const uint32_t prior=sparse.previous;
            uint32_t pairFirst=0;
            if(halfReady){
                for(int k=0;k<frames/2;k++)stagger[frames/2+k]=samples[2*k];
                staggered.frame(stagger);
                pairFirst=sparse.hear(time-frameMs/2,staggered);
            }
            for(int k=0;k<frames/2;k++)stagger[k]=samples[frames+2*k];
            halfReady=true;
            if(!pairFirst)pairFirst=sparse.hear(time,detector);
            if(req.level<2 && prior!=sparse.previous){
                value.lastPop=now;
            }
            for(int i=0;i<3;i++){
                auto& track=tracks[i];
                bool raised=track.hear(time,detector.hit[i]);
                const bool triple=raised;
                // Keep Strict as the original three-pop fallback.
                if(i<2 && pairFirst && !track.alert){
                    track.first=pairFirst;
                    track.alert=time;
                    raised=true;
                }
                if(raised && i==req.level){
                    holdUntil=now+160;
                    value.sparseAlert=!triple;
                    value.agreement=false;
                }
                value.trial.at[i]=tracks[i].alert;
            }
        }
        value.rawOnly=bypass;
        if(req.mode==Mode::Roast && armed && time>=startGate && silence<125 && !bypass){
            if(support.process(samples,time,req.level,evidence))value.agreement=true;
        }
        if(now<nextMeter && !(holdUntil && now>=holdUntil)) return false;
        nextMeter=now+200;
        value.updated=now;
        value.level=peak?int(std::lround(20.f*std::log10(peak/32768.f))):-96;
        value.clipped=clipping;
        value.silent=silence>=125;
        value.ready=detector.settled() && !value.silent;
        value.pops=evidence.cluster.count;
        if(req.level<2 && sparse.previous && time-sparse.previous<groupMs)
            value.pops=std::max(value.pops,1);
        if(holdUntil && now>=holdUntil) {
            value.first=evidence.first;
            value.alert=evidence.alert;
        }
        peak=0; clipping=false;
        return true;
    }
};
} // namespace crack
