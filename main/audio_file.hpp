#pragma once
#include "roast_audio.hpp"
#include "fc_examples.hpp"
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace roast_audio {
// Only the SD worker owns these handles. Exclusive opens preserve older batches.
// An interrupted recording has no COMPLETE row. The read-only web download API
// exposes closed recordings and labels files without a valid COMPLETE row.
class Writer {
    FILE *wav=nullptr,*csv=nullptr;
    uint32_t ms=0, lastTouch=0, lastSample=0;
    uint8_t heat=0,fan=0,drum=0,filter=0;
    bool seen=false;
    uint64_t budget=0;
    std::unique_ptr<char[]> buffer;
    crack::Detector detector;
    crack::Evidence learned;
    uint8_t stableFan=0,stableFilter=0;
    uint32_t stableSince=0,lastCandidate=0,segment=0;
    bool eligible=false;
    void review(const Block& b){
        bool gap=!seen || b.ms!=ms;
        if(gap)detector.reset();
        if(gap || b.touches!=lastTouch || std::abs(int(stableFan)-b.fan)>=5 ||
           drum!=b.drum || stableFilter!=b.filter || eligible!=b.eligible){
            stableSince=b.ms; stableFan=b.fan;stableFilter=b.filter;eligible=b.eligible;
            if(!learned.alert)learned={};
            ++segment;
        }
        detector.frame(b.pcm);
        Feature features;
        if(b.ms-lastCandidate<=80 || !detector.describe(features))return;
        lastCandidate=b.ms;
        const uint32_t at=b.ms-crack::Detector::delayMs;
        const bool use=eligible && at>=stableSince+2150;
        fprintf(csv,"%lu,%s,,,,,0,%lu",(unsigned long)at,use?"CANDIDATE":"CONTEXT",(unsigned long)segment);
        for(auto f:features)fprintf(csv,",%d",int(f));
        fprintf(csv,"\n");
        if(use && profile.bean(features))learned.hear(b.ms,true);
    }
    static FILE *create(const std::string& path) {
        int fd=open(path.c_str(),O_CREAT|O_EXCL|O_WRONLY,0666);
        if(fd<0)return nullptr;
        FILE* f=fdopen(fd,"wb");
        if(!f)close(fd);
        return f;
    }
    static bool closeFile(FILE*& f){
        if(!f)return false;
        bool ok=!ferror(f) && fflush(f)==0 && fsync(fileno(f))==0;
        if(fclose(f)!=0)ok=false;
        f=nullptr;
        return ok;
    }
    bool header(){
        constexpr unsigned rate=48000;
        static_assert(rate/1000*crack::frameMs==crack::frames);
        uint8_t h[44]{};
        auto put=[&](int offset,uint32_t n){for(int i=0;i<4;i++)h[offset+i]=uint8_t(n>>(8*i));};
        memcpy(h,"RIFF",4);put(4,36+ms*96);memcpy(h+8,"WAVEfmt ",8);
        put(16,16);h[20]=1;h[22]=1;put(24,rate);put(28,2*rate);
        h[32]=2;h[34]=16;memcpy(h+36,"data",4);put(40,ms*96);
        return fseek(wav,0,SEEK_SET)==0 && fwrite(h,1,sizeof h,wav)==sizeof h;
    }
    void event(uint32_t time,const char* label,uint32_t duration=0){
        if(time!=absent)fprintf(csv,"%lu,%s,,,,,%lu\n",(unsigned long)time,label,(unsigned long)duration);
    }
    bool pad(uint32_t end){
        if(end<=ms)return true;
        if(end-ms>2000 || uint64_t(end)*96>budget)return false;
        event(ms,"GAP",end-ms);
        static const uint8_t zeros[96*16]{};
        while(ms<end){
            uint32_t n=std::min(uint32_t(16),end-ms);
            if(fwrite(zeros,96,n,wav)!=n)return false;
            ms+=n;
        }
        return true;
    }
public:
    bool opened()const{return wav && csv;}
    const char *begin(const std::string& base,uint64_t free){
        // Keep at least 12 MiB for the normal journal, JSON export, CSV and FAT.
        constexpr uint64_t reserve=12*1024*1024;
        if(free<reserve+1024*1024)return "Low space on SD card";
        budget=free-reserve;
        ms=lastSample=lastTouch=lastCandidate=segment=0;seen=false;learned={};
        buffer.reset(new(std::nothrow) char[16384]);
        if(!buffer)return "No SD audio buffer";
        wav=create(base+".wav");
        if(wav)csv=create(base+"_fc.csv");
        if(!opened() || setvbuf(wav,buffer.get(),_IOFBF,16384)!=0 || !header() ||
           fprintf(csv,"ms,event,bt_c,heat_pct,fan_pct,drum,duration_ms,segment,mid,high,balance,crest,attack,decay,tail,filter,ror_c_min,pressure_pa\n")<0){
            closeFile(wav);closeFile(csv);buffer.reset();return "Cannot create SD audio files";
        }
        event(0,"CHARGE");
        if(profile.valid)event(0,"MODEL_LOADED");
        return nullptr;
    }
    const char *writeBlock(const Block& b){
        if(!opened() || b.ms<ms || b.ms>3602000)return "Audio timing error";
        if(uint64_t(b.ms+4)*96>budget)return "Low SD space - recording stopped";
        review(b);
        if(!pad(b.ms) || fwrite(b.pcm,1,sizeof b.pcm,wav)!=sizeof b.pcm)return "Audio gap or SD write error";
        ms+=4;
        if(seen && lastTouch!=b.touches)event(b.ms,"TOUCH");
        if(!seen || b.ms-lastSample>=250 || heat!=b.heat || fan!=b.fan || drum!=b.drum || filter!=b.filter){
            fprintf(csv,"%lu,SAMPLE,",(unsigned long)b.ms);
            if(std::isfinite(b.bt))fprintf(csv,"%.2f",double(b.bt));
            // Append only. Preserve the feature columns and short event/footer rows.
            fprintf(csv,",%u,%u,%u,0,,,,,,,,,%u,",unsigned(b.heat),unsigned(b.fan),unsigned(b.drum),unsigned(b.filter));
            if(std::isfinite(b.ror))fprintf(csv,"%.2f",double(b.ror));
            fputc(',',csv);
            if(b.pressurePa!=crack::Pressure::unknown)fprintf(csv,"%d",int(b.pressurePa));
            fputc('\n',csv);
            filter=b.filter;
            lastSample=b.ms;heat=b.heat;fan=b.fan;drum=b.drum;
        }
        lastTouch=b.touches;seen=true;
        return ferror(csv)||ferror(wav)?"Audio SD write failed":nullptr;
    }
    const char *end(const Marks& marks){
        if(!opened())return "No recording open";
        bool ok=seen && !marks.error && pad(marks.end);
        if(!header())ok=false;
        if(!closeFile(wav))ok=false;
        buffer.reset();
        event(marks.manual,"MANUAL_FC");
        event(marks.first,"DETECTOR_FIRST");
        event(marks.alert,"DETECTOR_ALERT");
        if(learned.alert){event(learned.first,"MODEL_FIRST");event(learned.alert,"MODEL_ALERT");}
        event(marks.end,marks.reason);
        event(ms,ok?"COMPLETE":"INCOMPLETE");
        if(!closeFile(csv))ok=false;
        return marks.error?marks.error:ok?nullptr:"Audio incomplete - check SD card";
    }
};
} // namespace roast_audio
