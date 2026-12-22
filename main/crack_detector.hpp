#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace crack {

// 48 kHz PCM. One frame is four milliseconds. All history is band power
// or event times. Optional recording is independent. Times are milliseconds.
constexpr int frames = 192;
constexpr uint32_t frameMs = 4;
constexpr uint32_t groupMs = 10000;
constexpr uint32_t settleMs = 1800;
constexpr float listenC = 170.f;
constexpr uint32_t minRoastSec = 120;

struct Biquad {
    float y1=0, y2=0;
    float step(float diff, float b, float a1, float a2) {
        const float y = b*diff + a1*y1 - a2*y2;
        y2=y1; y1=y;
        return y;
    }
};

struct Bands {
    float mid=0, high=0;
    int peak=0;
    float midFloor=0, highFloor=0;
};

// The same fixed-gain mic can see very different fan levels. Compare a
// candidate both with its local baseline and with the sound immediately
// before and after it. A sustained increase in fan speed is not a pop.
class Detector {
    Biquad mid{}, high{};
    float x1=0, x2=0, midFloor=0, highFloor=0;
    Bands ring[17]{};
    int head=0;
    uint32_t age=0, lastHit[3]{};
public:
    int peak=0;
    bool hit[3]{};
    int contrast=0; // Extra headroom over both adaptive noise gates; display only.
    void reset() { *this=Detector{}; }
    // Review pass, on the recorded mono channel. Include near misses too.
    bool describe(std::array<int8_t,7>& out) const {
        if(!settled())return false;
        auto at=[&](int i)->const Bands&{return ring[(head+i)%17];};
        const auto& p=at(6);
        if(p.peak<60 || p.peak>=32760 || p.mid<2*p.midFloor || p.high<2.5f*p.highFloor)return false;
        auto energy=[&](int i){return at(i).mid+at(i).high;};
        const float e=energy(6);
        for(int i=1;i<=5;i++)if(e<=energy(6-i)||e<energy(6+i))return false;
        auto db=[](float ratio){return int8_t(std::clamp(std::lround(10.f*std::log10(ratio)),-63L,63L));};
        out={db(p.mid/p.midFloor),db(p.high/p.highFloor),db(p.high/p.mid),
             db(float(p.peak)*p.peak/e),db(3*e/(energy(0)+energy(2)+energy(4))),
             db(3*e/(energy(7)+energy(8)+energy(9))),db(3*e/(energy(12)+energy(14)+energy(16)))};
        return true;
    }
    bool settled() const { return age*frameMs >= settleMs; }
    static constexpr uint32_t delayMs=10*frameMs;
    bool frame(const int16_t *in, int stride=1) {
        hit[0]=hit[1]=hit[2]=false;
        Bands b;
        for (int i=0;i<frames;i++) {
            const int x=in[i*stride];
            b.peak=std::max(b.peak,std::abs(x));
            // Broad band-pass filters: 3.5 and 11 kHz, Q=1.25, fs=48000.
            // No assumption that a bean has a single fixed crack frequency.
            float d=x-x2; x2=x1; x1=float(x);
            float m=mid.step(d,.15635952f,1.5132763f,.68728096f);
            float h=high.step(d,.39372172f,.15827039f,.21255656f);
            b.mid+=m*m; b.high+=h*h;
        }
        peak=b.peak;
        b.mid=b.mid/frames+4.f;
        b.high=b.high/frames+4.f;
        float alpha=age?.005f:1.f;
        midFloor+=alpha*(b.mid-midFloor);
        highFloor+=alpha*(b.high-highFloor);
        b.midFloor=midFloor;
        b.highFloor=highFloor;
        ring[head]=b;
        head=(head+1)%17;
        ++age;
        if (!settled()) return false;
        const auto& p=ring[(head+6)%17];
        if (p.peak<=60 || p.mid<=4.4f*p.midFloor || p.high<=8.f*p.highFloor) return false;
        // Peak relative to [-24,-8] ms and [+32,+40] ms.
        for(int i : {0,1,2,3,4,14,15,16}) {
            const auto& q=ring[(head+i)%17];
            if (p.mid<=2.275f*q.mid || p.high<=3.5f*q.high) return false;
        }
        constexpr float scale[]={.8f,1.f,1.25f};
        for(int i=0;i<3;i++){
            if(p.mid<=5.5f*scale[i]*p.midFloor || p.high<=10.f*scale[i]*p.highFloor)continue;
            hit[i]=age-lastHit[i]>20;
            lastHit[i]=age;
        }
        bool distinct=hit[1];
        if(distinct){
            const float margin=std::min(p.mid/(5.5f*p.midFloor),p.high/(10.f*p.highFloor));
            contrast=std::clamp(int(3.f*(margin-1.f)),0,5);
        }
        return distinct;
    }
};


// Three distinct, non-metronomic impulses. Do not count both channels,
// echoes, or the leading and trailing edges of a tap as separate beans.
struct Cluster {
    uint32_t times[3]{};
    int count=0;
    void expire(uint32_t now) {
        while(count && now-times[0]>groupMs) {
            for(int i=1;i<count;i++) times[i-1]=times[i];
            --count;
        }
    }
    bool add(uint32_t when) {
        expire(when);
        if(count && when-times[count-1]<=80) return false;
        if(count==3) {times[0]=times[1];times[1]=times[2];--count;}
        times[count++]=when;
        if(count<3 || when-times[0]<350) return false;
        auto a=times[1]-times[0], b=when-times[1];
        return std::max(a,b)-std::min(a,b)>25;
    }
};

struct Evidence {
    uint32_t first=0, alert=0;
    Cluster cluster{};
    bool hear(uint32_t now, bool pop) {
        if (alert || now<Detector::delayMs) return false;
        auto t=now-Detector::delayMs;
        cluster.expire(t);
        if(!pop || !cluster.add(t)) return false;
        first=cluster.times[0];
        alert=now;
        return true;
    }
};

} // namespace crack
