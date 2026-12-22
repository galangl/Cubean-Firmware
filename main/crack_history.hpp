#pragma once
#include "core.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace crack {
// Only snapshots of completed roasts. No reference profile or inferred FC
// becomes a training label. All accesses use the controller's existing lock.
struct Example {
    char beans[64]{};
    float grams=0, temp=0;
    static Example make(const char* label,float weight,float bt) {
        Example x;
        if(!label || !std::isfinite(weight) || weight<0 || weight>10000 ||
           !std::isfinite(bt) || bt<165 || bt>225)return x;
        size_t n=0;bool gap=false;
        for(const unsigned char *s=(const unsigned char*)label;*s;s++){
            if(*s<=32){gap=n>0;continue;}
            if(n+size_t(gap)+1>=sizeof x.beans)return {};
            if(gap){x.beans[n++]=' ';gap=false;}
            x.beans[n++]=char(*s>='A'&&*s<='Z'?*s-'A'+'a':*s);
        }
        x.grams=weight;x.temp=bt;return x;
    }
    bool matches(const Example& q)const{
        if(!temp||!q.temp||std::strcmp(q.beans,beans)!=0)return false;
        if(grams==0||q.grams==0)return grams==q.grams;
        return std::fabs(grams-q.grams)<=q.grams*.10f+.01f;
    }
};
struct Target {
    float bt=0;
    unsigned count=0;
    bool general=false,spread=false;
};
struct History {
    std::array<Example,100> entries{};
    size_t used=0,head=0;
    void add(Example e){
        if(!e.temp)return;
        entries[head]=e;head=(head+1)%entries.size();
        if(used<entries.size())used++;
    }
    void completed(const cubean::Core& c){
        if(c.running || c.events[cubean::FCs]<120 || c.events[cubean::Drop]<=c.events[cubean::FCs])return;
        add(Example::make(c.beans.c_str(),c.weight,c.eventTemps[cubean::FCs]));
    }
    Target estimate(const cubean::Core& c)const{
        auto q=Example::make(c.beans.c_str(),c.weight,190);
        float list[100];unsigned n=0;
        for(size_t i=0;i<used;i++)if(entries[i].matches(q))list[n++]=entries[i].temp;
        if(!n)return {};
        std::sort(list,list+n);
        const float mid=(list[(n-1)/2]+list[n/2])*.5f;
        // Withhold a single ETA when even the middle of the sample disagrees.
        const bool spread=list[n-1-n/4]-list[n/4]>8.f;
        return {spread?0.f:mid,n,!q.beans[0],spread};
    }
};
inline History history;
} // namespace crack
