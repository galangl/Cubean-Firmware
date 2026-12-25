#include "fc_replay_rows.hpp"
// Rules the first-crack path must keep. Synthetic impulses, not roast audio.
#include "../main/crack_monitor.hpp"
#include "../main/crack_gauge.hpp"
#include <cassert>
#include <initializer_list>
#include <random>
#include <vector>
using namespace crack;
struct Rig{
    Stream s;Request req{Mode::Roast,1,1,0,true,1};
    std::mt19937 rng{7};std::normal_distribution<float> n{0,1};
    uint32_t t=120000,touch=0,firstTouch=0;
    int16_t pcm[2*frames]{};
    std::vector<uint32_t> pops;
    float amp=9000;
    // Clicks last about 3 ms and may straddle blocks.
    void run(uint32_t until){
        for(;t<until;t+=4){
            for(int i=0;i<frames;i++){
                float x=40*n(rng);
                for(auto p:pops){
                    const float k=(float(t)-4-float(p))*48+i;
                    if(k>=0 && k<900)x+=amp*std::exp(-k/110)*(std::sin(k*.46f)+std::sin(k*1.4f));
                }
                pcm[2*i]=int16_t(std::clamp(x,-32767.f,32767.f));
            }
            s.input(req,t,touch,pcm,{firstTouch});firstTouch=0;
        }
    }
};
int main(){
    static_assert(Detector::delayMs==40);
    for(uint32_t tap:{126000u,126700u}){
        Rig r;r.req.level=2;r.pops={125000,125900,130600};r.run(126000);
        r.s.pause();r.t+=900;
        TouchLatch latch;latch.post(tap);latch.post(126850);
        r.firstTouch=latch.take();++r.touch;
        assert(r.firstTouch==tap && !latch.take());
        r.run(131000);
        if(tap==126000)assert(!r.s.value.alert);
        else assert(r.s.value.alert && r.s.value.first<125100 && r.s.value.heard()==3);
    }
    {   // A 500 ms outage plus 352 ms drain on a 4 ms block grid.
        Rig live;live.pops={127752,128652};
        Stream replay;ReplayRows csv;cubean::Core core;
        const std::vector<Row> rows={{120000,2,NAN,0,0,352},{125000,2,NAN,0,0,852}};
        while(live.t<131000){
            const auto t=live.t;
            if(t==125000){live.t+=500;continue;}
            live.run(t+4);
            if(csv.advance(rows,t,core,t))csv.input(replay,live.req,t,live.pcm);
        }
        assert(live.s.value.alert && live.s.value.first<127850);
        assert(replay.value.alert==live.s.value.alert && replay.value.first==live.s.value.first);
    }
    for(bool blank:{false,true}){
        Rig r;r.pops={125000,125900};
        ReplayRows csv;cubean::Core core;core.running=true;core.started=1000;
        Panel panel;panel.toggle();
        const std::vector<Row> rows={{120000,0,190,40,1,0},{122000,0,190,40,1,0},
            {124800,0,190,40,1,0},{124900,0,blank?NAN:190.f,40,1,0}};
        Stream replay;
        while(r.t<127700){
            const auto t=r.t;const auto now=core.started+t;
            r.run(t+4);csv.advance(rows,t,core,now);
            auto req=panel.request(core,now);
            if(t==124900)assert(core.fresh(now)!=blank);
            csv.input(replay,req,now,r.pcm);
        }
        assert(bool(replay.value.alert)!=blank);
    }
    assert(Background::required(0)==3 && Background::required(1.f/6)==3);
    assert(Background::required(1)==6 && Background::required(14)==27);
    assert(metronomic(700,700) && metronomic(700,1400) && metronomic(1210,1180) && !metronomic(400,610));
    {   Background b;b.observe(60000);
        for(uint32_t t=60500;t<120000;t+=1000)b.add(t);
        assert(b.expected()>9.5f && b.expected()<10.5f);
        Background busy;busy.observe(60000);  // far more knocks than the exact list holds
        for(uint32_t t=60500;t<120000;t+=200)busy.add(t);
        assert(busy.knocksBefore(119000,60000)>=200 && b.knocksBefore(119000,60000)>=40);
        Background fresh;fresh.observe(60000);
        for(uint32_t t=61000;t<69000;t+=500)fresh.add(t);
        assert(fresh.expected()==0); // an onset does not raise its own bar
        b.observe(400000);assert(b.expected()==0);
    }
    for(int level=0;level<3;level++){ // three irregular pops alert at every setting
        Rig r;r.req.level=level;r.pops={125000,125900,127300};r.run(129000);
        assert(r.s.value.alert && r.s.value.agreement);
        assert(r.s.value.first>=124990 && r.s.value.first<=125020);
    }
    {   Rig r;r.pops={125000,126000};r.run(129000);   // sparse pair, after the beat check
        assert(r.s.value.alert>127000 && r.s.value.alert<127200 && r.s.value.sparseAlert && r.s.value.heard()==2);
        Rig fast;fast.req.level=0;fast.pops=r.pops;fast.run(126400);
        assert(fast.s.value.alert && fast.s.value.alert<126100);
        Rig strict;strict.req.level=2;strict.pops=r.pops;strict.run(131000);assert(!strict.s.value.alert);
    }
    {   // A genuine close pair survives the extra rhythm check. Strict stays quiet.
        Rig r;r.req.level=0;r.pops={125000,125600};r.run(126000);
        assert(!r.s.value.alert && !r.s.value.trial.at[0]);
        r.run(126700);
        assert(r.s.value.alert && r.s.value.sparseAlert && r.s.value.first<125100);
        assert(r.s.value.trial.at[0]==r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    for(bool jitter:{false,true}){ // A skipped middle tick can straddle the spacing cutoff.
        Rig r;r.req.level=0;
        r.pops={125000,jitter?125345u:125300u,jitter?125705u:125600u};r.run(128000);
        assert(!r.s.value.alert);
        for(auto at:r.s.value.trial.at)assert(!at);
    }
    for(int kind:{0,1,2}){ // A mask can make two fast ticks look like a wide pair.
        Rig r;r.req.level=0;
        for(uint32_t t=125000;t<132000;t+=300)r.pops.push_back(t);
        r.run(125500);
        if(kind==0)++r.touch;
        if(kind==1)++r.req.drive;
        if(kind==2){r.s.pause();r.t+=900;}
        r.run(132000);assert(!r.s.value.alert);
        for(auto at:r.s.value.trial.at)assert(!at);
    }
    for(uint32_t offset:{0u,1u,2u,3u}){
        // Saturated edges and their tails are not valid pops in either framing.
        Rig r;r.amp=30000;r.pops={125000+offset,125900+offset,127300+offset};
        r.run(128000);assert(!r.s.value.alert && !r.s.value.pops);
        for(auto at:r.s.value.trial.at)assert(!at);
        // Quiet, unclipped pops must still work on the same stream.
        r.amp=320;r.pops={128200,129100,130500};r.run(131000);
        assert(r.s.value.alert && r.s.value.first>=128190);
        for(auto at:r.s.value.trial.at)assert(at);
    }
    for(int level:{1,2}){ // a drum beat, then the same beat with one tick lost
        Rig r;r.req.level=level;
        for(uint32_t t=123000;t<150000;t+=900)if(t!=123000+900*7)r.pops.push_back(t);
        r.run(150000);assert(!r.s.value.alert);
    }
    {   Rig r;r.pops={125000,125900};r.run(126050);   // touch between pops
        r.run(126300);++r.touch;r.pops.push_back(127700);r.run(129000);
        assert(r.s.value.alert && r.s.value.first<125100);
    }
    {   Rig r;r.pops={125000};r.run(125090);++r.touch;  // the tap itself is not a pop
        r.pops.push_back(126000);r.run(130500);assert(!r.s.value.alert && !r.s.value.trial.at[0]);
    }
    {   Rig r;r.pops={125000};r.run(125090);++r.touch;++r.req.drive; // tap on a fan button
        r.pops.push_back(128600);r.run(133000);assert(!r.s.value.alert);
    }
    {   // Retracting the tap's own sound must restore the genuine first pop.
        Rig r;r.pops={125000,125900,127000};r.run(125980);++r.touch;r.run(130000);
        assert(r.s.value.sparseAlert && r.s.value.alert && r.s.value.first<125100);
        assert(r.s.value.trial.at[0] && r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    for(uint32_t tap:{126500u,126800u}){ // a tap can look like a third pop or the expected tick
        Rig r;r.pops={125000,125900,tap};r.run(tap+52);++r.touch;r.run(130000);
        assert(r.s.value.alert && r.s.value.sparseAlert && r.s.value.first<125100);
        assert(r.s.value.trial.at[1]==r.s.value.alert && !r.s.value.trial.at[2]);
    }
    for(uint32_t delay:{100u,244u}){ // rolling back a tick after the original deadline
        Rig r;for(uint32_t t=125000;t<133000;t+=900)r.pops.push_back(t);
        r.run(126800+delay);++r.touch;r.run(133000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    {   // A weak tap passing only the broadband path cannot confirm a drum pair.
        Rig r;r.pops={125000,125900,126500,126800,127700,128600,129500};
        r.run(126400);r.amp=140;r.run(126552);++r.touch;r.amp=9000;r.run(130000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    {   Rig r;r.pops={125000,125900};r.run(126100);   // fan step keeps earlier pops
        ++r.req.drive;r.pops.push_back(128250);r.run(130000); // not a multiple of 900
        assert(r.s.value.alert && r.s.value.first<125100);
    }
    {   Rig r;r.req.level=2;r.pops={125000,125900};r.run(126100); // Dismiss drops them
        ++r.req.revision;r.pops.push_back(128250);r.run(131000);assert(!r.s.value.alert);
    }
    {   // Audio gap from a sound cue: pops just before it survive, unless a tap came with it.
        for(bool tap:{false,true}){
            Rig r;r.req.level=2;r.pops={125000,125900,130600};r.run(126000);r.s.pause();
            if(tap)++r.touch;
            r.t+=900;r.run(131000);
            assert(tap?!r.s.value.alert:(r.s.value.alert && r.s.value.first<125100));
        }
    }
    for(uint32_t tap:{126904u,127100u,127252u}){ // new touch during or just after the drain
        Rig r;r.req.level=2;r.pops={125000,125900,130600};r.run(126000);
        r.s.pause();r.t+=900;r.run(tap);++r.touch;r.run(131000);
        assert(r.s.value.alert && r.s.value.first<125100 && r.s.value.heard()==3);
    }
    for(int level:{1,2}){ // never publish a third pop still in the touch lookback
        Rig r;r.req.level=level;r.pops={125000,125900,126500};r.run(126712);
        assert(!r.s.value.alert && !r.s.value.trial.at[level]);
        ++r.touch;r.run(130000);
        assert(!r.s.value.trial.at[2]);
        if(level==1)assert(r.s.value.sparseAlert && r.s.value.alert==r.s.value.trial.at[1]);
        else assert(!r.s.value.alert);
    }
    for(uint32_t tap:{127132u,127300u}){ // a tap after both pops keeps the prompt and its trial
        Rig r;r.pops={125000,126000};r.run(tap);++r.touch;r.run(129000);
        assert(r.s.value.alert && r.s.value.trial.at[1]==r.s.value.alert && r.s.value.heard()==2);
    }
    {   // Two knocks that join the background during the wait still block the pair.
        Rig r;r.pops={123000,125000,132500,134500};r.run(126000);++r.req.revision;r.run(137000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1]);
    }
    {   // So do two heard just before alerts were armed.
        Rig r;r.req.eligible=false;r.pops={123500,125000,127000,128000};r.run(126000);r.req.eligible=true;r.run(130000);
        assert(!r.s.value.alert && !r.s.value.trial.at[0] && !r.s.value.trial.at[1]);
    }
    for(bool previous:{false,true}){ // a retracted tap must not become a machine knock
        Rig r;r.req.eligible=false;r.pops={123000,125000,140000,141000};
        if(previous)r.pops.push_back(124500);
        r.run(125090);++r.touch;r.run(130000);r.req.eligible=true;r.run(144000);
        assert(bool(r.s.value.alert)==!previous && bool(r.s.value.trial.at[0])==!previous);
        assert(r.s.value.needed==(previous?6:4)); // one or two knocks in 20 s
    }
    {   // A tap while draining DMA after Dismiss cannot erase older knocks.
        Rig r;r.pops={123000,125000,139500,140400};r.run(137000);++r.req.revision;
        r.run(137100);++r.touch;r.run(143000);
        assert(!r.s.value.alert && !r.s.value.trial.at[0] && r.s.value.needed>3);
    }
    {   // The pre-arm knock and first pop can share a one-second background bin.
        Rig r;r.req.eligible=false;r.pops={123000,125100,125700,135300};r.run(125400);
        r.req.eligible=true;r.run(138000);
        assert(!r.s.value.alert && !r.s.value.trial.at[0] && !r.s.value.trial.at[1]);
    }
    for(bool two:{false,true}){ // arming splits a second before the pair's own bin
        Rig r;r.req.eligible=false;r.pops={125100,126000,127000};
        if(two)r.pops.push_back(125300);
        r.run(125500);r.req.eligible=true;r.run(129000);
        assert(bool(r.s.value.trial.at[0])==!two && bool(r.s.value.trial.at[1])==!two);
    }
    {   // A single knock must not be counted twice at either boundary.
        Background b;b.add(125100);b.observe(127000);
        assert(b.knocksBefore(125700,125500)==1);
        b.observe(136000);assert(b.knocksBefore(126000,125500)==1);
    }
    for(int level:{0,1}){
        // Spacing from a recorded roast: an early pop, then a pair 14 s later.
        // One stray sound must not count as a knocking machine.
        Rig r;r.req.level=level;r.pops={128200,142000,147500};r.run(152000);
        assert(r.s.value.alert && r.s.value.sparseAlert && r.s.value.first>141900);
    }
    for(uint32_t gap:{9000u,9700u}){ // a wide pair is not its own background
        Rig r;r.pops={125900,125900+gap};r.run(139000);assert(r.s.value.alert && r.s.value.sparseAlert);
    }
    for(int level:{1,2})for(int kind=0;kind<3;kind++)for(uint32_t at:{126000u,126300u,126700u}){
        // A drum tick has just begun when a tap, fan step or cue hides some beats.
        Rig r;r.req.level=level;for(uint32_t t=125000;t<140000;t+=900)r.pops.push_back(t);
        r.run(at);if(kind==0)++r.touch;if(kind==1)++r.req.drive;if(kind==2){r.s.pause();r.t+=900;}
        r.run(140000);assert(!r.s.value.alert);
    }
    {   // Ticks closer than the sparse spacing still establish the drum rhythm.
        Rig base;base.run(124900);
        for(uint32_t period:{260u,280u,300u,310u,325u,345u}){
            for(uint32_t offset:{0u,60u,180u}){
                Rig r=base;
                for(uint32_t t=125000;t<129000;t+=period)r.pops.push_back(t);
                r.run(125000+3*period+offset);++r.touch;r.run(129000);
                assert(!r.s.value.alert);
                for(auto at:r.s.value.trial.at)assert(!at);
            }
        }
    }
    for(int level:{1,2})for(uint32_t tap:{126000u,128000u}){
        // Neither a single missed tick nor a tap in the short gap can
        // explain both missing beats at 125900 and 126800.
        Rig r;r.req.level=level;r.pops={125000,127700,128600};r.run(tap);++r.touch;r.run(130000);
        assert(r.s.value.alert && !r.s.value.sparseAlert && r.s.value.first<125100);
        assert(r.s.value.trial.at[1] && r.s.value.trial.at[2]);
    }
    for(int kind:{1,2}){ // a small timing error must not compound over masked ticks
        Rig r;for(uint32_t t=125000;t<132000;t+=900)r.pops.push_back(t==125900?t+16:t);
        r.run(126300);
        if(kind==1)++r.req.drive;
        else {r.s.pause();r.t+=900;}
        r.run(132000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    {   // Frame alignment alone can move the first audible tick after a cue.
        Rig r;for(uint32_t t=125000;t<130000;t+=375)r.pops.push_back(t);
        r.run(125750);r.s.pause();r.t+=900;r.run(130000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1] && !r.s.value.trial.at[2]);
    }
    for(bool drum:{true,false}){ // a tap hides one beat, a fan step hides two
        Rig r;
        if(drum)for(uint32_t t=125000;t<134000;t+=900)r.pops.push_back(t);
        else r.pops={125000,126800,129940};
        r.run(125700);++r.touch;r.run(127100);++r.req.drive;r.run(134000);
        assert(bool(r.s.value.alert)==!drum && bool(r.s.value.trial.at[1])==!drum);
        assert(bool(r.s.value.trial.at[2])==!drum);
        if(!drum)assert(r.s.value.first<125100 && !r.s.value.sparseAlert);
    }
    {   // The same interruption only delays a real pair.
        Rig r;r.pops={125000,125900};r.run(126300);++r.req.drive;r.run(131000);
        assert(r.s.value.alert && r.s.value.alert<129500 && r.s.value.sparseAlert);
    }
    for(bool drum:{true,false}){ // 1980 ms plus tolerance hits the two-second cap
        Rig r;r.pops={125000,126980};
        if(drum)r.pops.push_back(129020);
        r.run(130000);
        assert(bool(r.s.value.alert)==!drum && bool(r.s.value.trial.at[1])==!drum);
    }
    for(bool drum:{true,false}){ // a slow tick can arrive during the publication guard
        Rig r;r.pops={125000,127100};
        if(drum)r.pops.push_back(129200);
        r.run(130000);
        assert(bool(r.s.value.alert)==!drum && bool(r.s.value.trial.at[1])==!drum);
        if(!drum)assert(r.s.value.sparseAlert && r.s.value.alert<129200);
    }
    {   // A background bin enters during the guard, after the three-pop decision.
        Rig r;r.req.level=2;r.req.eligible=false;
        r.pops={125100,125600,132000,133000,134900};
        r.run(130000);r.req.eligible=true;r.run(135500);
        assert(r.s.value.alert && r.s.value.alert<135000 && r.s.value.needed==6);
        assert(r.s.value.heard()==3);
    }
    {   // Repeated fan steps cannot keep an expired Standard pair alive.
        Rig r;r.pops={125000,125900};
        for(uint32_t t=126300;t<=144300;t+=2000){r.run(t);++r.req.drive;}
        r.run(149000);
        assert(!r.s.value.alert && !r.s.value.trial.at[1] && !r.s.value.pops);
        // A new, irregular sound can also release a held pair before poll().
        PairGate gate;gate.hear(125900,{125000,125900},{},{});gate.defer(136000);
        assert(!gate.hear(136100,{},{},{}).second);
    }
    {   // One loud pop must not raise the noise floor for the ones that follow.
        Detector d;std::mt19937 g(3);std::normal_distribution<float> n(0,1);int16_t x[frames];
        float loud=0;int hits=0;
        for(int k=0;k<1200;k++){
            for(int i=0;i<frames;i++){
                const float a=k==700?30000.f:k==800?2600.f:0;
                loud=a*std::exp(-i/110.f)*(std::sin(i*.46f)+std::sin(i*1.4f))*.5f;
                x[i]=int16_t(150*n(g)+loud);
            }
            hits+=d.frame(x);
        }
        assert(hits==2);
    }
    {   // The slower setting is still scored after the faster one has alerted.
        cubean::Core c;c.running=true;c.session=9;c.started=1000;c.temp=196;c.fan=40;
        Panel p;p.toggle();uint64_t now=c.started+200000;c.lastRx=now;
        auto req=p.request(c,now);assert(req.mode==Mode::Roast && req.eligible);
        Reading r;r.first=199000;r.alert=199500;r.trial.at[0]=199000;r.trial.at[1]=199500;
        p.publish(req,r,0,c,now);assert(p.suggested(c,now) && p.reading.alert==199500);
        now+=2000;c.lastRx=now;c.fan+=10;const auto key=p.revision;
        req=p.request(c,now);assert(req.mode==Mode::Roast && p.revision==key && p.suggested(c,now));
        c.events[cubean::FCs]=202;p.batch.mark=202000;
        now=c.started+203000;c.lastRx=now;req=p.request(c,now);assert(req.mode==Mode::Roast && req.eligible);
        r.alert=r.first=0;r.trial.at[2]=202900;p.publish(req,r,0,c,now);
        assert(p.batch.at[2]==202900 && p.batch.loss(2)==0 && p.reading.alert==199500);
        assert(p.request(c,now).mode==Mode::Idle);
    }
    {   Panel p;cubean::Core c;c.running=true;c.session=2;c.started=0;c.temp=180;c.ror=NAN;
        const uint64_t now=200000;c.lastRx=now;p.toggle();p.session=2;
        auto& r=p.reading;r.updated=r.lastPop=now;r.ready=true;r.pops=2;
        assert(gauge(p,c,now,true).pops==2);
        r.needed=9;assert(gauge(p,c,now,true).pops==0 && gauge(p,c,now,true).percent==0);
    }
}
