// Replay a recorded roast through the production first-crack path.
//   g++ -O2 -std=c++17 -I main tests/fc_replay.cpp main/vendor/pid_v1/PID_v1.cpp -o fc_replay
//   ./fc_replay roast_12345678.wav roast_12345678_fc.csv
// Build again with -I <older checkout>/main to compare two versions on the
// same audio. BT, fan, drum and touches come from the CSV; filter changes are
// not recorded there. Early prompts are dismissed as false alarms.
#include "crack_monitor.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
struct Row{uint32_t ms;int kind;float bt;int fan,drum;uint32_t len;}; // 0 sample, 1 touch, 2 gap
int main(int argc,char** argv){
    if(argc!=3){std::fprintf(stderr,"usage: fc_replay roast.wav roast_fc.csv\n");return 2;}
    FILE* w=std::fopen(argv[1],"rb");uint8_t h[44];
    if(!w || std::fread(h,1,44,w)!=44 || std::memcmp(h,"RIFF",4) || std::memcmp(h+36,"data",4) ||
       h[22]!=1 || h[34]!=16 || (h[24]|h[25]<<8)!=48000){std::fprintf(stderr,"Need the recorder's 48 kHz mono PCM16 WAV\n");return 2;}
    std::vector<int16_t> pcm;int16_t buf[4096];
    for(size_t n;(n=std::fread(buf,2,4096,w))>0;)pcm.insert(pcm.end(),buf,buf+n);
    std::fclose(w);
    FILE* f=std::fopen(argv[2],"r");if(!f){std::perror(argv[2]);return 2;}
    std::vector<Row> rows;char line[256];uint32_t mark=0;
    while(std::fgets(line,sizeof line,f)){
        char* c[8]{};int n=0;
        for(char* p=line;p && n<8;){c[n++]=p;p=std::strchr(p,',');if(p)*p++=0;}
        if(n<7 || line[0]<'0' || line[0]>'9')continue;
        Row r{uint32_t(std::strtoul(c[0],nullptr,10)),-1,NAN,0,0,0};
        if(!std::strcmp(c[1],"SAMPLE")){r.kind=0;if(*c[2])r.bt=std::strtof(c[2],nullptr);r.fan=std::atoi(c[4]);r.drum=std::atoi(c[5]);}
        else if(!std::strcmp(c[1],"TOUCH"))r.kind=1;
        else if(!std::strcmp(c[1],"GAP")){r.kind=2;r.len=std::strtoul(c[6],nullptr,10);}
        else if(!std::strcmp(c[1],"MANUAL_FC"))mark=r.ms;
        if(r.kind>=0)rows.push_back(r);
    }
    std::fclose(f);
    std::stable_sort(rows.begin(),rows.end(),[](auto&a,auto&b){return a.ms<b.ms;});
    if(mark)std::printf("Manual FC %u:%04.1f\n",mark/60000,mark%60000/1000.);else std::printf("No manual FC mark\n");
    using namespace crack;static Stream stream;
    for(int level=0;level<3;level++){
        cubean::Core core;core.running=true;core.session=1;core.started=1000;
        panel=Panel{};panel.toggle();stream.interrupt();core.session=level+2;
        book={};
        for(int i=0;level!=1 && i<4;i++){
            Trial t{{200000,200000,200000},201000,0};
            if(level==2)t.rejected=3;else t.at[1]=t.at[2]=0;
            book.add(t);
        }
        size_t next=0;uint32_t taps=0,skip=0;int early=0;bool done=false;
        std::printf("%-9s",levelName(level));
        for(size_t k=0;(k+1)*frames<=pcm.size();k++){
            const uint32_t ms=uint32_t(k*frameMs);const uint64_t now=core.started+ms+frameMs;
            for(;next<rows.size() && rows[next].ms<=ms;next++){
                const auto& r=rows[next];
                if(r.kind==1)++taps;
                else if(r.kind==2)skip=r.ms+r.len;
                else{core.fan=r.fan;core.drum=r.drum;if(std::isfinite(r.bt)){core.temp=r.bt;core.lastRx=now;}}
            }
            if(ms<skip)continue;
            int16_t block[2*frames]{};
            for(int i=0;i<frames;i++)block[2*i]=pcm[k*frames+i];
            auto req=panel.request(core,now);
            if(req.mode==Mode::Idle){stream.interrupt();continue;}
            if(stream.input(req,now,taps,block))panel.publish(req,stream.value,0,core,now);
            if(!panel.reading.alert)continue;
            const auto r=panel.reading;
            const bool tooSoon=mark && r.alert+12000<mark;
            std::printf(" | %s alert %u:%04.1f first %u:%04.1f%s",tooSoon?"EARLY":"FC?",r.alert/60000,r.alert%60000/1000.,
                        r.first/60000,r.first%60000/1000.,r.agreement?"":" raw only");
            if(!tooSoon){if(mark)std::printf(" (%+.1f s vs mark)",(double(r.alert)-mark)/1000);done=true;break;}
            ++early;panel.reject();
        }
        std::printf("%s | %d early\n",done?"":" | no alert",early);
    }
}
