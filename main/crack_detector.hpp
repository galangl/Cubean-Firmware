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
constexpr uint32_t touchLookback = 240, quietMs = 350;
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

// Two milliseconds of filtered energy. Any two neighbors make one analysis
// frame, so both 2 ms framings share a single pass through the filters.
struct Half { float mid=0, high=0; int peak=0; };
class Splitter {
    Biquad mid{}, high{};
    float x1=0, x2=0;
public:
    Half take(const int16_t* in,int stride=1){
        Half b;
        for(int i=0;i<frames/2;i++){
            const int x=in[i*stride];
            b.peak=std::max(b.peak,std::abs(x));
            // Broad band-pass filters: 3.5 and 11 kHz, Q=1.25, fs=48000.
            // No assumption that a bean has a single fixed crack frequency.
            float d=x-x2; x2=x1; x1=float(x);
            float m=mid.step(d,.15635952f,1.5132763f,.68728096f);
            float h=high.step(d,.39372172f,.15827039f,.21255656f);
            b.mid+=m*m; b.high+=h*h;
        }
        return b;
    }
};

// The same fixed-gain mic can see very different fan levels. Compare a
// candidate both with its local baseline and with the sound immediately
// before and after it. A sustained increase in fan speed is not a pop.
class Detector {
    Splitter split{};
    float midFloor=0, highFloor=0;
    Bands ring[17]{};
    int head=0;
    uint32_t age=0, lastHit[3]{};
    // Clipping can create a broadband edge in the neighboring frame as
    // well as the peak. Check the whole attack/decay window in both paths.
    bool clipped()const{
        for(const auto& b:ring)if(b.peak>=32760)return true;
        return false;
    }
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
        if(p.peak<60 || p.mid<2*p.midFloor || p.high<2.5f*p.highFloor || clipped())return false;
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
        const auto a=split.take(in,stride);
        return push(a,split.take(in+frames/2*stride,stride));
    }
    bool push(const Half& first,const Half& second) {
        hit[0]=hit[1]=hit[2]=false;
        Bands b;
        peak=b.peak=std::max(first.peak,second.peak);
        b.mid=(first.mid+second.mid)/frames+4.f;
        b.high=(first.high+second.high)/frames+4.f;
        // An impulse is not background. Without the cap one loud pop raises
        // the floor for about two seconds and hides the quieter ones after it.
        // A real step in fan noise still converges at 2% per 4 ms frame.
        const float alpha=age<200?1.f/(age+1):.005f;
        const float cap=5.f;
        const bool learn=age<50;
        midFloor+=alpha*((learn?b.mid:std::min(b.mid,cap*midFloor))-midFloor);
        highFloor+=alpha*((learn?b.high:std::min(b.high,cap*highFloor))-highFloor);
        b.midFloor=midFloor;
        b.highFloor=highFloor;
        ring[head]=b;
        head=(head+1)%17;
        ++age;
        if (!settled()) return false;
        const auto& p=ring[(head+6)%17];
        if (p.peak<=60 || p.mid<=4.4f*p.midFloor || p.high<=8.f*p.highFloor || clipped()) return false;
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


// Repeats at a steady period, including one missed beat, are machinery.
// 25 ms covers framing and jitter; 4% covers a drum that is slightly uneven.
inline bool metronomic(uint32_t a,uint32_t b){
    const float x=float(std::min(a,b)),y=float(std::max(a,b));
    const float tol=std::max(25.f,.04f*y);
    return y-x<=tol || std::fabs(y-2*x)<=tol;
}

// Only infer several missed beats where detection was actually masked.
// The shortest interruption is a tap (240 ms before, 350 ms after).
class BeatMasks {
    struct Span {uint32_t from=0,to=0;};
    std::array<Span,groupMs/(touchLookback+quietMs)+2> spans{};
    unsigned next=0;
    bool masked(uint32_t at)const{
        for(auto s:spans)
            if(s.to && at+frameMs>=s.from && at<=s.to+frameMs)return true;
        return false;
    }
    bool hidden(uint32_t start,uint32_t gap,uint32_t beats)const{
        for(uint32_t i=1;i<beats;++i)
            if(!masked(start+(gap*i+beats/2)/beats))return false;
        return true;
    }
public:
    bool interruptedSince(uint32_t at)const{return spans[next].to>=at;}
    void cover(uint32_t from,uint32_t to){
        auto& last=spans[next];
        if(last.to && from<=last.to+frameMs){
            last.from=std::min(last.from,from);last.to=std::max(last.to,to);
        }else{
            next=(next+1)%spans.size();
            spans[next]={from,to};
        }
    }
    bool steady(uint32_t first,uint32_t middle,uint32_t last)const{
        const auto a=middle-first,b=last-middle;
        if(metronomic(a,b))return true;
        if(!a || !b || spans[next].to<first)return false;
        const auto x=std::min(a,b),y=std::max(a,b);
        // Usually the shorter gap is one period. Two separate masks can
        // leave e.g. two and three periods. Require every intervening tick
        // in both gaps to be masked, and keep the >80 ms distinct-hit rule.
        for(uint32_t n=1;n<=x/81;++n){
            const uint32_t k=(y*n+x/2)/x;
            if(k<=n || k==2*n)continue; // already checked by metronomic
            // Apply the same 4% drift test to the elapsed span.
            if(std::fabs(float(y)-float(k*x)/n)>std::max(25.f+k*frameMs,.04f*y))continue;
            if(hidden(a<b?first:middle,x,n) && hidden(a>b?first:middle,y,k))return true;
        }
        return false;
    }
};

// Distinct, non-metronomic impulses: three on a quiet machine, more when it
// already knocks. Do not count both channels, echoes, or the leading and
// trailing edges of a tap as separate beans.
struct Cluster {
    static constexpr int cap=32;
    uint32_t times[cap]{};
    int count=0;
    void drop(int n){count-=n;for(int i=0;i<count;i++)times[i]=times[i+n];}
    void expire(uint32_t now) {
        int n=0;
        while(n<count && now-times[n]>groupMs)++n;
        if(n)drop(n);
    }
    // Keep the pops behind an alert until the prompt has been answered.
    void expireUnless(bool held,uint32_t now){
        if(!held && now>=Detector::delayMs)expire(now-Detector::delayMs);
    }
    void retract(uint32_t since){while(count && times[count-1]>=since)--count;}
    bool add(uint32_t when,int need=3,const BeatMasks& masks={}) {
        expire(when);
        if(count && when<=times[count-1]+80) return false;
        if(count==cap)drop(1);
        times[count++]=when;
        if(count<need || when-times[count-need]<350) return false;
        return !masks.steady(times[count-3],times[count-2],when);
    }
};

struct Evidence {
    uint32_t first=0, lastPop=0, alert=0;
    int need=3;
    Cluster cluster{};
    bool hear(uint32_t now, bool pop, int required=3, const BeatMasks& masks={}) {
        if (alert || now<Detector::delayMs) return false;
        auto t=now-Detector::delayMs;
        cluster.expire(t);
        if(!pop || !cluster.add(t,required,masks)) return false;
        need=required;
        first=cluster.times[cluster.count-need];
        lastPop=t;
        alert=now;
        return true;
    }
};

// How often this machine knocks when beans are not cracking. Counts one
// minute of impulses, skipping the latest ten seconds so an onset cannot
// raise its own bar. It starts during the baseline, before alerts are armed.
class Background {
    static constexpr uint32_t span=60,skip=groupMs/1000,size=span+skip+1;
    uint8_t bins[size]{};
    uint32_t sec=0,since=0;
    // Latest hits, newest first: for the duplicate filter, the touch
    // lookback, and to split the one second that a pop shares with a knock.
    static constexpr int kept=32;
    uint32_t recent[kept]{};
    bool started=false;
    float mean=0;
    void advance(uint32_t now){
        const uint32_t s=now/1000;
        if(!started){started=true;sec=since=s;}
        if(s<=sec)return;
        if(s-sec>=size)std::fill_n(bins,size,0);
        else for(uint32_t k=sec+1;k<=s;k++)bins[k%size]=0;
        sec=s;
        mean=average();
    }
    float average()const{
        if(sec<since+skip)return 0;
        const uint32_t covered=std::min(span,sec-skip-since+1);
        unsigned sum=0;
        for(uint32_t k=0;k<covered;k++)sum+=bins[(sec-skip-k)%size];
        return sum*float(skip)/std::max(covered,uint32_t(20));
    }
public:
    void observe(uint32_t now){advance(now);}
    void add(uint32_t when){
        advance(when);
        if(recent[0] && when<=recent[0]+80)return;
        for(int i=kept-1;i>0;--i)recent[i]=recent[i-1];
        recent[0]=when;
        auto& n=bins[(when/1000)%size];
        if(n<255)++n;
    }
    void retract(uint32_t from){
        // These bins are still excluded from the running mean.
        while(recent[0] && recent[0]>=from){
            --bins[(recent[0]/1000)%size];
            for(int i=0;i<kept-1;++i)recent[i]=recent[i+1];
            recent[kept-1]=0;
        }
    }
    // Impulses expected in one ten-second cluster window. The latest ten
    // seconds are excluded, so this only changes when the second does.
    float expected()const{return mean;}
    // The sparse path skips hits closer than 350 ms. Keep those hits
    // available for checking rhythm, including across a masked interval.
    bool steadySince(uint32_t first,uint32_t at,const BeatMasks& masks)const{
        return recent[0]==at && recent[2]>=first &&
               masks.steady(recent[2],recent[1],recent[0]);
    }
    // Knocks in the past minute before the pops being judged. The latest ten
    // seconds count only up to armed: anything heard before alerts could be
    // raised is the machine, anything after may be beans.
    int knocksBefore(uint32_t first,uint32_t armed)const{
        int n=0;
        const uint32_t own=first/1000;
        for(uint32_t k=0;k<skip+span && k<=sec;k++){
            const auto s=sec-k;
            if(s<own && (k>=skip || s<armed/1000))n+=bins[s%size];
        }
        // Split both boundary seconds by timestamp. Older arming bins
        // have already been counted in full above.
        for(auto t:recent){
            if(!t || t>=first)continue;
            const auto s=t/1000;
            if(s==own){
                if(t<armed || s+skip<=sec)++n;
            }else if(s==armed/1000 && s+skip>sec && t<armed)++n;
        }
        return n;
    }
    // Smallest cluster that chance alone makes in roughly 0.1% of windows
    // (normal approximation to a Poisson tail). Three on a quiet machine.
    // A roast holds many windows: a 1% bar still gave frequent false prompts.
    static int required(float mean){
        return std::max(3,int(std::ceil(1.f+mean+3.1f*std::sqrt(mean))));
    }
};

} // namespace crack
