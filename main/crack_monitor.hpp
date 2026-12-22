#pragma once
#include "crack_detector.hpp"
#include "core.hpp"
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
    bool operator==(const Request& r) const {
        return mode==r.mode && session==r.session && revision==r.revision && origin==r.origin;
    }
};

struct Reading {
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
        if(session!=c.session) { clear(); session=c.session; }
        if(checkUntil && !checking(c,now)) { checkUntil=0; ++revision; reading={}; }
        if(error) return {};
        if(checking(c,now)) return {Mode::Check,session,revision,checkUntil-10000};
        if(!enabled || !window(c,now,review) || reading.alert) {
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
        return {Mode::Roast,session,revision,c.started};
    }
    void publish(const Request& req, const Reading& data, int err,
                 const cubean::Core& c, uint64_t now,bool review=false) {
        if(req.mode==Mode::Idle || !(req==request(c,now,review))) return;
        if(err) { error=err; checkUntil=0; reading={}; }
        else reading=data;
    }
};
inline Panel panel;

// A burst of queued DMA frames can arrive in a single tick. Timestamp
// events from the PCM clock within a continuous run, not from read calls.
class Stream {
    Detector detector;
    Evidence evidence;
    Request running;
    uint64_t resume=0, lastRead=0, nextMeter=0, holdUntil=0;
    uint32_t finger=0, time=0;
    int peak=0, silence=0;
    bool clipping=false;
public:
    Reading value;
    void interrupt() {
        running={}; evidence={}; detector.reset(); value={};
        peak=silence=0; clipping=false; time=0; holdUntil=0;
    }

    // Interleaved left mic + right DAC reference on this BSP. Reject
    // stale DMA after a pause, touch vibrations, queued speaker echoes
    // and gaps. A click cannot be corroborated across one of these gaps.
    bool input(const Request& req, uint64_t now, uint32_t touch, const int16_t* samples) {
        if(req.mode==Mode::Idle) { interrupt(); return false; }
        if(!(req==running) || finger!=touch || now<lastRead || now-lastRead>150) {
            interrupt();
            running=req; finger=touch; resume=now+350; nextMeter=resume+200;
        }
        lastRead=now;
        if(now<resume || now<req.origin) return false;
        if(time==0) time=uint32_t(now-req.origin);
        else time+=frameMs;
        bool pop=detector.frame(samples,2);
        peak=std::max(peak,detector.peak);
        clipping|=detector.peak>=32760;
        if(silence>=125 && detector.peak>=8) { detector.reset(); pop=false; }
        silence=detector.peak<8?silence+1:0;
        if(silence>=125) {
            evidence={}; holdUntil=0;
            if(silence==125) detector.reset();
        }
        if(req.mode==Mode::Roast && pop){value.lastPop=now;value.contrast=detector.contrast;}
        if(req.mode==Mode::Roast && evidence.hear(time,pop)) holdUntil=now+160;
        if(now<nextMeter && !(holdUntil && now>=holdUntil)) return false;
        nextMeter=now+200;
        value.updated=now;
        value.level=peak?int(std::lround(20.f*std::log10(peak/32768.f))):-96;
        value.clipped=clipping;
        value.silent=silence>=125;
        value.ready=detector.settled() && !value.silent;
        value.pops=evidence.cluster.count;
        if(holdUntil && now>=holdUntil) {
            value.first=evidence.first;
            value.alert=evidence.alert;
        }
        peak=0; clipping=false;
        return true;
    }
};
} // namespace crack
