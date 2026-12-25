#pragma once
#include "crack_monitor.hpp"
#include <vector>

struct Row{uint32_t ms;int kind;float bt;int fan,drum;uint32_t len;int filter=0;}; // 0 sample, 1 touch, 2 gap
struct ReplayRows {
    size_t next=0;
    uint32_t taps=0,skip=0,firstTouch=0;
    bool advance(const std::vector<Row>& rows,uint32_t ms,cubean::Core& core,uint64_t now){
        for(;next<rows.size() && rows[next].ms<=ms;next++){
            const auto& r=rows[next];
            if(r.kind==1){
                if(!firstTouch)firstTouch=uint32_t(core.started+r.ms);
                ++taps;
            }else if(r.kind==2)skip=std::max(skip,r.ms+r.len);
            else{
                core.fan=r.fan;core.drum=r.drum;
                if(r.filter>=1 && r.filter<=5)core.filter=r.filter;
                core.temp=r.bt; // A blank SAMPLE is NAN and immediately invalidates BT.
                if(std::isfinite(r.bt))core.lastRx=now;
            }
        }
        return ms>=skip;
    }
    bool input(crack::Stream& stream,const crack::Request& req,uint64_t now,const int16_t* block){
        // roast_audio::State::push already removed the drain from recorded PCM.
        const crack::InputTiming timing{firstTouch,true};
        firstTouch=0;
        return stream.input(req,now,taps,block,timing);
    }
};
