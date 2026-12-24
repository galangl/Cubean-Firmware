// Synthetic A/B bench for the first-crack path. Drives the production Panel
// and Stream through a Core, block by block, exactly as audio.cpp does.
//   g++ -O2 -std=c++17 -I main tests/fc_scenarios.cpp main/vendor/pid_v1/PID_v1.cpp -o fc_scenarios
// Compile a second copy with -I <older checkout>/main to compare versions.
// Arguments: seeds, level 0-2, scenario name filter, first seed.
// The sounds are synthetic. This checks logic, not real-roast accuracy.
#include "crack_monitor.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>
using namespace crack;
struct Pop{double at;float amp;};
struct Scene{const char* name;bool fc,metro,poisson,late,touch,fan,loud;float drop;bool tumble=false;};
struct Outcome{uint32_t first=0,alert=0;int early=0;std::array<uint32_t,3> trial{};};
static void burst(std::vector<float>& pcm,double at,float amp,std::mt19937& rng){
    std::uniform_real_distribution<float> u(0,1);
    float f[5],a[5],p[5];
    const float lo[]={700,2500,4500,8000,11000},hi[]={1500,4500,8000,11000,15000};
    for(int i=0;i<5;i++){f[i]=lo[i]+(hi[i]-lo[i])*u(rng);a[i]=.5f+u(rng);p[i]=6.283f*u(rng);}
    const float tau=48.f*(1.f+2.f*u(rng));
    const size_t s=size_t(at*48000);
    for(int n=0;n<1100 && s+n<pcm.size();n++){
        float env=std::exp(-n/tau)*std::min(1.f,n/8.f),x=0;
        for(int i=0;i<5;i++)x+=a[i]*std::sin(6.283185f*f[i]*n/48000.f+p[i]);
        pcm[s+n]+=amp*env*x*.45f;
    }
}
static constexpr double T0=60,Arm=120,FC=240,End=290; // seconds from CHARGE
static Outcome play(const Scene& sc,unsigned seed,int level,double* dsp){
    std::mt19937 rng(seed*7919+17);
    std::normal_distribution<float> g(0,1);
    std::uniform_real_distribution<double> u(0,1);
    const double len=End-T0;
    std::vector<float> pcm(size_t(len*48000)+2000);
    float lp=0;
    for(auto& x:pcm){float w=g(rng);lp+=.12f*(w-lp);x=130*w+700*lp;}
    auto amp=[&](float med){return med*std::exp(.45f*g(rng));};
    if(sc.fc){
        // Inhomogeneous Poisson onset, 0.15/s growing to 3/s in 40 s.
        for(double t=FC;t<End;){
            double rate=.15+2.85*std::min(1.,(t-FC)/40);
            t+=-std::log(1-u(rng))/rate;
            if(t<End)burst(pcm,t-T0,amp(sc.loud&&u(rng)<.35?26000:4200),rng);
        }
    }
    if(sc.metro){
        const double period=.9+.6*u(rng);
        for(double t=(sc.late?170+5*u(rng):T0)+u(rng);t<End;t+=period)
            if(u(rng)>=sc.drop)burst(pcm,t-T0+.004*g(rng)+.02,amp(4200),rng);
    }
    if(sc.poisson)for(double t=T0;;){
        t+=-std::log(1-u(rng))/.10;if(t>=End)break;
        burst(pcm,t-T0,amp(4200),rng);
    }
    if(sc.tumble)for(double t=T0;;){ // beans on drum: 12 soft clicks a second
        t+=-std::log(1-u(rng))/12;if(t>=End)break;
        burst(pcm,t-T0,amp(900),rng);
    }
    cubean::Core core;
    core.running=true;core.session=3;core.started=1000;core.fan=40;core.drum=60;
    book={};panel=Panel{};panel.toggle();
    for(int i=0;level!=1&&i<4;i++){ // steer the learned level through its public path
        Trial t{{200000,200000,200000},201000,0};
        if(level==2){t.rejected=3;}else t.at[1]=0,t.at[2]=0;
        book.add(t);
    }
    static Stream stream;stream=Stream{};
    Outcome out;uint32_t taps=0;
    int16_t block[2*frames];
    const size_t blocks=size_t(len*250);
    double nextTouch=FC-3+4*u(rng),nextFan=FC-6+5*u(rng);
    for(size_t k=0;k<blocks;k++){
        const double t=T0+(k+1)*.004;
        const uint64_t now=core.started+uint64_t(std::lround(t*1000));
        core.temp=t<Arm?160:t<FC?172+(t-Arm)*.18:194+(t-FC)*.1;core.lastRx=now;
        if(sc.touch && t>=nextTouch){ // finger down for ~100 ms, polled every 30 ms
            if(k%8==0)++taps;
            if(t>nextTouch+.1)nextTouch=t+4+3*u(rng);
        }
        if(sc.fan && t>=nextFan){core.fan+=5;nextFan=t+5+3*u(rng);if(core.fan>90)core.fan=40;}
        for(int i=0;i<frames;i++){
            block[2*i]=int16_t(std::clamp(pcm[k*frames+i],-32768.f,32767.f));block[2*i+1]=0;
        }
        auto req=panel.request(core,now);
        if(req.mode==Mode::Idle){stream.interrupt();continue;}
        auto a=std::chrono::steady_clock::now();
        bool pub=stream.input(req,now,taps,block);
        *dsp+=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();
        if(pub)panel.publish(req,stream.value,0,core,now);
        if(panel.reading.alert && !out.alert){
            if(sc.fc && panel.reading.alert<FC*1000){ // false alarm: dismiss and listen on
                ++out.early;panel.reject();
            }else{out.first=panel.reading.first;out.alert=panel.reading.alert;if(!sc.fc)break;}
        }
    }
    for(int i=0;i<3;i++)out.trial[i]=panel.batch.at[i];
    return out;
}
int main(int argc,char** argv){
    const int seeds=argc>1?std::atoi(argv[1]):30,level=argc>2?std::atoi(argv[2]):1;
    const char* only=argc>3?argv[3]:"";const int offset=argc>4?std::atoi(argv[4]):0;
    const Scene scenes[]={
        {"FC, quiet machine"            ,1,0,0,0,0,0,0,0},
        {"FC, mixed loud and soft pops" ,1,0,0,0,0,0,1,0},
        {"FC, screen touched every 4-7s",1,0,0,0,1,0,0,0},
        {"FC, fan +5% every 5-8s"       ,1,0,0,0,0,1,0,0},
        {"FC, touches and fan steps"    ,1,0,0,0,1,1,0,0},
        {"FC, steady drum tick"         ,1,1,0,0,0,0,0,0},
        {"FC, random knocks 6/min"      ,1,0,1,0,0,0,0,0},
        {"FC, beans tumbling"           ,1,0,0,0,0,0,0,0,true},
        {"No FC, fan noise only"        ,0,0,0,0,0,0,0,0},
        {"No FC, beans tumbling"        ,0,0,0,0,0,0,0,0,true},
        {"No FC, steady drum tick"      ,0,1,0,0,0,0,0,0},
        {"No FC, tick with 15% gaps"    ,0,1,0,0,0,0,0,.15f},
        {"No FC, tick starts mid-roast" ,0,1,0,1,0,0,0,0},
        {"No FC, random knocks 6/min"   ,0,0,1,0,0,0,0,0}};
    std::printf("%-31s %9s %7s %8s %8s\n","scenario","false","missed","median s","p90 s");
    double dsp=0;
    for(const auto& sc:scenes){
        if(!std::strstr(sc.name,only))continue;
        int falseRoasts=0,missed=0;std::vector<double> lag;
        for(int s=0;s<seeds;s++){
            auto o=play(sc,s+offset,level,&dsp);
            falseRoasts+=sc.fc?o.early>0:o.alert>0;
            if(sc.fc){if(o.alert)lag.push_back(o.alert/1000.-FC);else ++missed;}
        }
        std::sort(lag.begin(),lag.end());
        if(sc.fc&&lag.size())std::printf("%-31s %5d/%-3d %7d %8.1f %8.1f\n",sc.name,falseRoasts,seeds,missed,lag[lag.size()/2],lag[lag.size()*9/10]);
        else std::printf("%-31s %5d/%-3d %7s %8s %8s\n",sc.name,falseRoasts,seeds,"-","-","-");
        std::fflush(stdout);
    }
    std::printf("Stream::input %.2f s host CPU\n",dsp);
}
