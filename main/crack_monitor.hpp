#pragma once
#include "crack_detector.hpp"
#include "fc_spectral.hpp"
#include "core.hpp"
#include "fc_learning.hpp"
#include <atomic>

namespace crack {

// Latch the first poll until the audio worker reads it. Repeated polls
// during a cue must not overwrite the time of a simultaneous tap.
struct TouchLatch {
    std::atomic<uint32_t> pending{0};
    void post(uint32_t now){
        uint32_t empty=0;
        pending.compare_exchange_strong(empty,now?now:1,std::memory_order_relaxed);
    }
    uint32_t take(){return pending.exchange(0,std::memory_order_relaxed);}
};
inline TouchLatch touches;
struct InputTiming {
    uint32_t firstTouch=0; // low 32 bits of app_now(), zero if unavailable
    bool drained=false;    // recorded PCM has already skipped the DMA tail
};

enum class Mode { Idle, Check, Roast };
struct Request {
    Mode mode=Mode::Idle;
    uint32_t session=0, revision=0;
    uint64_t origin=0;
    bool eligible=true;
    int level=1;
    // Fan, drum or filter changed. Learn the new noise level, but keep the
    // pops already heard. A new revision still discards them.
    uint32_t drive=0;
    bool operator==(const Request& r) const {
        return mode==r.mode && session==r.session && revision==r.revision &&
               origin==r.origin && drive==r.drive;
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
    int needed=3; // Pops in ten seconds for an alert, given this machine's knocks.
    bool ready=false, clipped=false, silent=false;
    // Pops behind the alert: two for a sparse pair, otherwise the cluster.
    int alertPops=3;
    int heard() const {return sparseAlert?2:alertPops;}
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
    uint64_t driveChanged=0;
    uint8_t fan=0, drum=0, filter=0;
    uint64_t checkUntil=0;
    uint32_t revision=0, session=0, drive=0;
    Reading reading{};
    int error=0;
    void clear() {
        ++revision; reading={}; checkUntil=0; error=0; trackingDrive=false; driveChanged=0;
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
    // After an alert keep scoring the other sensitivities, up to the instant
    // past the mark at which Trial::loss stops accepting them. Otherwise the
    // slower setting looks as though it missed every roast the faster one caught.
    bool scoring(const cubean::Core& c,uint64_t now) const {
        if(excluded || (batch.at[0] && batch.at[1] && batch.at[2]))return false;
        if(c.events[cubean::FCs]<0)return reading.alert!=0;
        // A manual mark can precede every detector. Keep the same bounded
        // scoring grace with recording off. No prompt can follow the mark.
        return batch.mark && now<c.started+batch.mark+4000;
    }
    bool listening(const cubean::Core& c,uint64_t now,bool review) const {
        return window(c,now,review || scoring(c,now));
    }
    Request request(const cubean::Core& c,uint64_t now,bool review=false) {
        if(session!=c.session) { clear(); session=c.session; batch={}; excluded=false; level=book.choose(); }
        if(checkUntil && !checking(c,now)) { checkUntil=0; ++revision; reading={}; }
        if(error) return {};
        if(checking(c,now)) return {Mode::Check,session,revision,checkUntil-10000};
        const bool eligible=listening(c,now,review);
        const bool baseline=c.running && c.events[cubean::FCs]<0 && c.events[cubean::Drop]<0 &&
            !c.fault && !c.maintenance && !c.cooling && !c.assist.calBusy() && c.fresh(now) && c.elapsed(now)>=15;
        if(!enabled || (!eligible && !baseline) || (reading.alert && !scoring(c,now))) {
            trackingDrive=false;
            return {};
        }
        // A fan step or drum/filter change can sound like a crack. Invalidate
        // even an in-flight block and settle again at the new noise level.
        // Pops heard before the change still count toward the cluster.
        // Accumulate small fan changes so a one-point trim doesn't continually
        // restart detection. This also covers commands from HiBean and ARC.
        if(!trackingDrive || std::abs(int(c.fan)-fan)>=5 || drum!=c.drum || filter!=c.filter) {
            if(trackingDrive)driveChanged=now;
            trackingDrive=true;
            ++drive;
            fan=c.fan; drum=c.drum; filter=c.filter;
        }
        return {Mode::Roast,session,revision,c.started,eligible,level,drive};
    }
    void publish(const Request& req, const Reading& data, int err,
                 const cubean::Core& c, uint64_t now,bool review=false) {
        if(req.mode==Mode::Idle || !(req==request(c,now,review))) return;
        if(err) { error=err; checkUntil=0; if(!reading.alert)reading={}; }
        else if(req.mode==Mode::Check || req.eligible==listening(c,now,review)){
            if(req.mode==Mode::Roast && req.eligible && (c.events[cubean::FCs]<0 || scoring(c,now))){
                for(int i=0;i<3;i++)if(!batch.at[i])batch.at[i]=data.trial.at[i];
            }
            // The prompt on screen is keyed to this alert. Do not replace it.
            // Preserve post-mark comparisons for the SD log. suggested()
            // checks the event table and cannot prompt after a manual mark.
            if(!reading.alert)reading=data;
        }
    }
};
inline Panel panel;

// Secondary advisory for sparse onset. Require two isolated, broadband
// peaks on the same stream, including one strong high band.
// No link to heat, event marking, stored examples, or a particular roast time.
struct SparsePair {
    static constexpr uint32_t spacing=350;
    uint32_t previous=0;
    bool strong=false;
    struct Found { uint32_t first=0, second=0; };
    static bool fits(const Detector& detector,bool& clearHigh){
        std::array<int8_t,7> f{};
        if(!detector.describe(f) || f[0]<6 || f[1]<7 || f[2]<-6 || f[2]>4 ||
           f[4]<6 || f[5]<3 || f[6]<6) return false;
        clearHigh=f[1]>=10;
        return true;
    }
    Found hear(uint32_t at,bool clearHigh){
        if(previous && at<previous+spacing) return {};
        Found pair;
        if(previous && at-previous<=groupMs && (strong||clearHigh))pair={previous,at};
        previous=at; strong=clearHigh;
        return pair;
    }
};
// Two ticks of a drum look just like two pops. Wait one more interval
// (two seconds at most) before trusting a pair: a beat cancels it and
// silences pairs briefly, anything irregular confirms it at once.
class PairGate {
    static constexpr uint32_t maxWait=2000;
    SparsePair::Found held{};
    uint32_t due=0,muted=0;
    // A wide pair may finish its normal beat check after the first pop
    // ages out. Interruptions must not extend the life of the second pop.
    void expire(uint32_t now){
        if(held.second && now-held.second>groupMs)held={};
    }
    static uint32_t interval(const SparsePair::Found& pair){
        const uint32_t gap=pair.second-pair.first;
        return gap+std::max(gap/25,uint32_t(25));
    }
    static uint32_t wait(const SparsePair::Found& pair){
        return std::min(interval(pair),maxWait)+Detector::delayMs+frameMs;
    }
public:
    // A pair only one or two sparse spacings apart can be every other
    // tick. A control change can also hide ticks between wider pairs.
    // In either case Sensitive shares Standard's beat check.
    bool immediate(uint32_t at,const BeatMasks& masks)const{
        return held.second==at && held.second-held.first>2*SparsePair::spacing &&
               !masks.interruptedSince(held.first);
    }
    // Restart even if a late tap restored a pair past its old deadline.
    void defer(uint32_t now){
        if(held.second)due=std::max(due,now+wait(held));
    }
    SparsePair::Found hear(uint32_t at,const SparsePair::Found& pair,const BeatMasks& masks,
                           const Background& knocks){
        expire(at);
        if(held.second && at>=held.second+SparsePair::spacing){
            if(masks.steady(held.first,held.second,at) || knocks.steadySince(held.first,at,masks)){
                held={};muted=at+groupMs;
            }
            else {auto ready=held;held={};return ready;}
        }
        if(pair.second && at>=muted){
            // The sparse path can skip the middle tick. Count it even
            // when the machine stops before a fourth sound.
            if(knocks.steadySince(pair.first,at,masks)){muted=at+groupMs;return {};}
            held=pair;
            due=pair.second+wait(pair);
        }
        return {};
    }
    bool capped()const{return interval(held)>=maxWait;}
    SparsePair::Found poll(uint32_t now,uint32_t guard){
        expire(now);
        if(!held.second || now<due+guard)return {};
        auto ready=held;held={};return ready;
    }
};
// Only the raw path can publish an alert. Agreement means every pop behind
// that alert is also present after noise subtraction.
class Corroboration {
    LightSpectrum spectrum;
    Splitter split{};
    Detector filtered,offset;
    Half carry{};
    int16_t delayed[frames+64]{};
    uint32_t seen[32]{};
    unsigned next=0;
    void note(const Detector& d,uint32_t now,int level){
        bool clear=false;
        if(d.hit[level] || SparsePair::fits(d,clear))seen[next++%32]=now-Detector::delayMs;
    }
public:
    // New noise level. Pops already confirmed stay confirmed.
    void relearn(){
        spectrum.reset(); split={}; filtered.reset(); offset.reset(); carry={};
        std::fill_n(delayed,64,0);
    }
    void reset(){relearn();std::fill_n(seen,32,0);}
    void process(const int16_t* stereo,uint32_t t,int level){
        // Pad the FFT latency to three whole detector frames (12 ms).
        spectrum.process(stereo,delayed+64);
        const auto a=split.take(delayed),b=split.take(delayed+frames/2);
        std::copy_n(delayed+frames,64,delayed);
        offset.push(carry,a);filtered.push(a,b);carry=b;
        note(offset,t-12-frameMs/2,level);note(filtered,t-12,level);
    }
    bool has(uint32_t when)const{
        for(auto s:seen)if(s && (s>when?s-when:when-s)<=12)return true;
        return false;
    }
};
class Stream {
    // Don't publish a prompt or score while a touch can still retract its
    // last pop. The detector has already waited delayMs for the decay.
    static constexpr uint32_t guardMs=touchLookback-Detector::delayMs+frameMs;
    // One sensitivity: its current evidence and its own machine-noise rate.
    struct Track { Evidence evidence{}; Background knocks{}; };
    Corroboration support;
    bool bypass=false;
    unsigned slow=0;
    // The same filtered energy in two framings, 2 ms apart, so a pop split
    // across a frame boundary in one is centered in the other.
    Splitter split{};
    Half carry{};
    Detector detector,staggered;
    // Sparse candidates are at least 350 ms apart. Only the latest one
    // can be a tap in the 240 ms lookback, including a spurious third tick.
    SparsePair sparse{},priorSparse{};
    PairGate gate{},priorGate{};
    Background pairKnocks{};
    Track tracks[3]{};
    SparsePair::Found basis{};
    bool armed=false;
    uint32_t startGate=0, quietUntil=0;
    BeatMasks masks{};
    Request running;
    uint64_t resume=0, lastRead=0, nextMeter=0, holdUntil=0;
    uint32_t finger=0, time=0;
    int peak=0, silence=0;
    bool clipping=false;
    uint32_t session=0;
    uint64_t origin=0;
    void forget(){
        for(auto& t:tracks)t.evidence={};
        sparse={};gate={};basis={};value={};value.rawOnly=bypass;holdUntil=0;
    }
    void relearn(){detector.reset();staggered.reset();support.relearn();}
    // A tap reaches the microphone before the touch poll reports it.
    void retract(uint32_t tapTime){
        // After a restart only the previous knock history survives. No
        // samples from this stream can be retracted until its clock starts.
        if(!time)return;
        const uint32_t since=tapTime>touchLookback?tapTime-touchLookback:0;
        masks.cover(since,tapTime);
        pairKnocks.retract(since);
        for(auto& t:tracks){
            t.knocks.retract(since);
            auto& e=t.evidence;
            // A delayed pair can be decided long after both pops were heard.
            if(e.alert && e.lastPop>=since){e.alert=e.first=e.lastPop=0;}
            if(!e.alert)e.cluster.retract(since);
        }
        if(sparse.previous && sparse.previous>=since){
            sparse=priorSparse;
            gate=priorGate;
        }
        if(holdUntil && !tracks[running.level].evidence.alert){
            holdUntil=0;value.sparseAlert=value.agreement=false;
        }
    }
    void raise(int i,bool pair,uint64_t now,int level){
        if(i!=level)return;
        holdUntil=now+guardMs;value.sparseAlert=pair;value.agreement=false;
    }
    // A machine that keeps knocking makes chance pairs; leave those batches to
    // the larger clusters. One sound is not a pattern: on a recorded roast the
    // only one in eight minutes was an early pop, 14 s before the next.
    bool knocking(uint32_t first)const{
        // Compare pop times, before the detector's decision delay.
        return pairKnocks.knocksBefore(first,startGate-Detector::delayMs)>=2;
    }
    // One framing of one block. at is the time of the candidate pop.
    void listen(const Detector& d,uint32_t end,uint64_t now,const Request& req){
        const uint32_t at=end-Detector::delayMs;
        if(end<Detector::delayMs || at<quietUntil)return;
        bool clear=false;
        const bool broad=SparsePair::fits(d,clear);
        if(broad)pairKnocks.add(at);
        for(int i=0;i<3;i++)if(d.hit[i])tracks[i].knocks.add(at);
        if(!armed || end<startGate)return;
        if(d.hit[req.level]){value.lastPop=now;value.contrast=d.contrast;}
        for(int i=0;i<3;i++){
            auto& t=tracks[i];
            if(t.evidence.hear(end,d.hit[i],Background::required(t.knocks.expected()),masks))raise(i,false,now,req.level);
        }
        if(!broad)return;
        const auto prior=sparse;
        auto pair=sparse.hear(at,clear);
        if(prior.previous==sparse.previous)return;
        priorSparse=prior;
        priorGate=gate;
        if(req.level<2)value.lastPop=now;
        if(pair.second && knocking(pair.first))pair={};
        // An irregular third hit can confirm a pair even when it passes
        // only the broadband path. A later touch must retract that hit.
        const auto ready=gate.hear(at,pair,masks,pairKnocks);
        // Check only a pair the gate just accepted, after the rhythm veto.
        if(gate.immediate(at,masks))advise(0,pair,end,now,req.level);
        for(int i:{0,1})advise(i,ready,end,now,req.level,at);
    }
    // Strict always needs a cluster.
    void advise(int i,const SparsePair::Found& pair,uint32_t end,uint64_t now,int level,
                uint32_t confirmingHit=0){
        auto& e=tracks[i].evidence;
        if(!pair.second || e.alert || knocking(pair.first))return;
        e.first=pair.first;e.lastPop=confirmingHit?confirmingHit:pair.second;e.alert=end;
        if(i==level)basis=pair;
        raise(i,true,now,level);
    }
    bool corroborated(const Evidence& e)const{
        if(value.sparseAlert)return support.has(basis.first) && support.has(basis.second);
        const auto& c=e.cluster;
        for(int i=c.count-e.need;i<c.count;i++)if(i<0 || !support.has(c.times[i]))return false;
        return true;
    }
public:
    Reading value;
    // Bound DSP cost on slower boards; always retain unfiltered detection.
    void accountCost(uint32_t us){
        if(!armed || bypass)return;
        if(us>3400)slow+=2;else if(slow) --slow;
        if(slow>=12){bypass=true;value.rawOnly=true;value.agreement=false;}
    }
    void interrupt() {
        armed=false; running={}; split={}; carry={}; relearn(); support.reset(); forget();
        peak=silence=0; clipping=false; time=quietUntil=0;masks={};
    }
    // Speaker cue on the shared codec. The next block sees a gap: relearn
    // the noise level, keep what was already heard.
    void pause() { lastRead=0; }

    // Interleaved left mic + right DAC reference on this BSP. Reject
    // stale DMA after a pause, touch vibrations, queued speaker echoes
    // and gaps by masking them. Earlier pops stay in the cluster: people
    // adjust heat and fan most just when first crack is beginning.
    bool input(const Request& req, uint64_t now, uint32_t touch, const int16_t* samples, InputTiming timing={}) {
        if(req.mode==Mode::Idle) { interrupt(); return false; }
        const bool same=req.mode==running.mode && req.session==running.session &&
                        req.revision==running.revision && req.origin==running.origin;
        if(!same){
            if(req.session!=session || req.origin!=origin){
                bypass=false;slow=0;pairKnocks={};
                for(auto& t:tracks)t.knocks={};
                session=req.session;origin=req.origin;
            }
            interrupt();
            running=req;finger=touch;resume=timing.drained?now:now+350;nextMeter=resume+200;
        }else if(now<lastRead || now-lastRead>150){
            // Missing audio. Drain stale DMA and settle, as after a restart,
            // but a gap does not make the pops before it untrue.
            if(finger!=touch){
                // Unsigned subtraction handles device uptime wrapping at 2^32 ms.
                const auto age=uint32_t(now)-timing.firstTouch;
                const auto at=timing.firstTouch && now>=req.origin && age<=now-req.origin
                    ?uint32_t(now-req.origin-age):time;
                retract(std::max(time,at));
            }
            relearn();split={};carry={};
            finger=touch;resume=timing.drained?now:now+350;
        }else{
            // Mask a tap, including the time just before it was polled. A tap
            // on a fan or drum control changes both of these at once.
            const bool step=req.drive!=running.drive,tap=finger!=touch;
            // After reads resume, the PCM clock stays frozen until the
            // drain ends. A new touch belongs to the current roast time.
            const auto tapTime=lastRead<resume && now>=req.origin
                ?std::max(time,uint32_t(now-req.origin)):time;
            if(tap)retract(tapTime);
            if(step)relearn();
            if((tap||step) && time)quietUntil=tapTime+quietMs;
        }
        running=req;finger=touch;
        lastRead=now;
        if(now<resume || now<req.origin) return false;
        // Timestamp from the PCM clock within a continuous run, not from read
        // calls: queued DMA frames can arrive in a burst.
        const uint32_t wall=uint32_t(now-req.origin);
        const uint32_t previous=time;
        time=!time?wall:wall>time+150?wall:time+frameMs;
        if(armed!=req.eligible){
            armed=req.eligible; startGate=time+Detector::delayMs;
            forget();support.reset();
        }
        const auto a=split.take(samples,2),b=split.take(samples+frames,2);
        staggered.push(carry,a);detector.push(a,b);carry=b;
        peak=std::max(peak,detector.peak);
        clipping|=detector.peak>=32760;
        if(silence>=125 && detector.peak>=8)relearn();
        silence=detector.peak<8?silence+1:0;
        if(silence==125){relearn();forget();}
        auto& evidence=tracks[req.level].evidence;
        const bool roast=req.mode==Mode::Roast && silence<125;
        if(roast){
            pairKnocks.observe(time);
            if(!detector.settled() || time<quietUntil+Detector::delayMs){
                // Record candidate times, including the audio skipped by a cue.
                if(previous>=Detector::delayMs)
                    masks.cover(previous-Detector::delayMs,time-Detector::delayMs);
                gate.defer(time);
            }
            for(auto& t:tracks){t.knocks.observe(time);t.evidence.cluster.expireUnless(t.evidence.alert,time);}
            listen(staggered,time-frameMs/2,now,req);
            listen(detector,time,now,req);
            // When the two-second cap cuts the beat check short, keep
            // listening through the guard. Keep the original decision time.
            if(armed && time>=startGate){
                const auto waited=gate.capped()?guardMs:0;
                const auto ready=gate.poll(time,waited);
                if(ready.second)for(int i:{0,1})advise(i,ready,time-waited,now-waited,req.level);
            }
            value.needed=Background::required(tracks[req.level].knocks.expected());
            // Report a trial only after the guard below, so that a tap cannot
            // leave a decision in the batch that the prompt never showed.
            for(int i=0;i<3;i++){
                const auto at=tracks[i].evidence.alert;
                value.trial.at[i]=at && time>=at+guardMs?at:0;
            }
        }
        value.rawOnly=bypass;
        if(roast && armed && time>=startGate && !bypass && !value.alert){
            support.process(samples,time,req.level);
            if(evidence.alert && !value.agreement)value.agreement=corroborated(evidence);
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
        if(holdUntil && now>=holdUntil && value.trial.at[req.level]) {
            value.first=evidence.first;
            value.alertPops=evidence.need; // The live requirement can change during the guard.
            value.alert=evidence.alert;
            holdUntil=0; // Published once; later meter updates repeat it.
        }
        peak=0; clipping=false;
        return true;
    }
};
} // namespace crack
