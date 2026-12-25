#pragma once
#include "crack_monitor.hpp"
#include "fc_pressure.hpp"
#include <memory>
#include <new>
#include <cstdio>

namespace roast_audio {
using namespace cubean;
static_assert(crack::frames==192 && crack::frameMs==4);
constexpr unsigned slots=512;  // >2 s of audio, allocated only on explicit opt-in.
constexpr uint32_t absent=UINT32_MAX;
enum class Phase { Off, Armed, Recording, Closing, Saved, Error };
struct Block {
    uint32_t ms, touches;
    float bt,ror;
    int16_t pressurePa;
    uint8_t heat, fan, drum, filter;
    bool eligible;
    int16_t pcm[crack::frames];
};
struct Marks {
    uint32_t session=0, manual=absent, first=absent, alert=absent, end=0;
    const char *reason="STOP";
    const char *error=nullptr;
};
// Access only under coreMutex. Neither file operations nor I2S wait here.
struct State {
    std::unique_ptr<Block[]> buf;
    Phase phase=Phase::Off;
    uint64_t until=0, origin=0, resume=0, previous=0;
    uint32_t head=0, tail=0, next=0;
    char name[40]{};
    Marks marks;
    bool active() const {return phase==Phase::Recording;}
    bool pending() const {return active() || phase==Phase::Closing;}
    bool canArm(const Core& c,bool ready) const {
        return ready && !pending() && !c.running && !c.fault && !c.maintenance &&
               !c.cooling && !c.assist.calBusy();
    }
    void finish(const char *error) {
        phase=error?Phase::Error:Phase::Saved;
        marks.error=error;
        head=tail=0;
    }
    void stop(uint64_t now,const char *reason,const char *error=nullptr) {
        if(phase==Phase::Armed){phase=Phase::Off;return;}
        if(!active())return;
        marks.end=uint32_t(now-origin);
        marks.reason=reason;marks.error=error;
        phase=Phase::Closing;
    }
    void toggle(const Core& c,uint64_t now,bool ready) {
        if(phase==Phase::Armed || active()){stop(now,"USER_STOP");return;}
        if(!canArm(c,ready))return;
        if(!buf)buf.reset(new(std::nothrow) Block[slots]);
        if(!buf){finish("No audio buffer available");return;}
        name[0]=0;marks={};marks.session=c.session;
        phase=Phase::Armed;until=now+30*60000;
    }
    void observe(const Core& c,uint64_t now,bool halt=false) {
        const bool cancel=halt || c.fault || c.maintenance || c.cooling || c.assist.calBusy();
        if(phase==Phase::Armed){
            if(cancel || now>=until){phase=Phase::Off;return;}
            if(c.session==marks.session || !c.running)return;
            origin=c.started; marks.session=c.session; head=tail=next=0;
            previous=resume=0; phase=Phase::Recording;
        }
        if(!active())return;
        if(c.session!=marks.session){stop(now,"SESSION_CHANGE");return;}
        if(c.events[FCs]>=0 && marks.manual==absent)marks.manual=uint32_t(now-origin);
        if(c.events[Drop]>=0)stop(now,"DROP");
        else if(cancel || !c.running)stop(now,"STOP");
    }
    void push(uint32_t session,uint64_t now,const Core& c,const crack::Reading& r,
              uint32_t touch,const int16_t *stereo){
        if(!active() || marks.session!=session || session!=c.session || now<origin)return;
        if(!stereo){stop(now,"MIC_ERROR","Microphone error");return;}
        if(r.alert && marks.alert==absent){marks.first=r.first;marks.alert=r.alert;}
        // Drain queued DMA (8 x 1024 frames) on start and after interruptions.
        // The file writer pads missing time instead of shifting all later events.
        if(!previous || now-previous>150){resume=now+350;next=0;}
        previous=now;
        if(now<resume)return;
        if(head-tail>=slots){stop(now,"OVERRUN","Card too slow - audio incomplete");return;}
        uint32_t elapsed=uint32_t(now-origin);
        if(!next || elapsed>next+160)next=elapsed>=4?elapsed-4:0;
        Block& b=buf[head++%slots];b.ms=next;next+=crack::frameMs;
        b.bt=c.fresh(now)?c.temp:NAN;b.heat=c.heat;b.fan=c.fan;b.drum=c.drum;b.touches=touch;
        b.eligible=crack::window(c,now,true);b.filter=c.filter;
        b.ror=c.fresh(now)?c.ror:NAN;
        b.pressurePa=int16_t(crack::pressure.read(now,origin));
        for(int i=0;i<crack::frames;i++)b.pcm[i]=stereo[2*i];
    }
    bool pop(Block& b){
        if(head==tail)return false;
        b=buf[tail++%slots];return true;
    }
};
inline State capture;
} // namespace roast_audio
