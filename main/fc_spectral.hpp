#pragma once
#include "crack_detector.hpp"
#include <cstring>

namespace crack {
// Streaming light subtraction: 48 kHz, 512-point sqrt-Hann, 128-sample hop.
// All state lives on the audio worker's static Mic, never on its small stack.
// Output is delayed by exactly 512 samples. Zero-pad startup, no lookahead.
class LightSpectrum {
    static constexpr unsigned N=512,H=128,mask=N-1;
    struct Complex {float r,i;};
    Complex bins[N],w[N/2];
    float window[N],noise[N/2+1],ola[N];
    int16_t input[N];
    unsigned rev[N],pos=0,age=0;
    bool initialized=false;
    void init(){
        for(unsigned i=0;i<N;i++){
            unsigned v=0;
            for(unsigned k=i,n=N;n>1;n>>=1,k>>=1)v=(v<<1)|(k&1u);
            rev[i]=v;
            window[i]=std::sin(3.14159265359f*i/N);
            if(i<N/2){
                const float a=-6.28318530718f*i/N;
                w[i]={std::cos(a),std::sin(a)};
            }
        }
        initialized=true;
    }
    void fft(bool inverse){
        for(unsigned i=0;i<N;i++)if(i<rev[i])std::swap(bins[i],bins[rev[i]]);
        for(unsigned half=1;half<N;half*=2){
            const unsigned step=N/(half*2);
            for(unsigned i=0;i<N;i+=2*half){
                for(unsigned j=0;j<half;j++){
                    const auto c=w[j*step],x=bins[i+j],y=bins[i+j+half];
                    const float im=inverse?-c.i:c.i;
                    const float r=c.r*y.r-im*y.i, q=c.r*y.i+im*y.r;
                    bins[i+j]={x.r+r,x.i+q};
                    bins[i+j+half]={x.r-r,x.i-q};
                }
            }
        }
    }
    void block(){
        if(!initialized)init();
        for(unsigned i=0;i<N;i++)bins[i]={input[(pos+i)&mask]*window[i],0};
        fft(false);
        const float a=age<100?1.f/(age+1):H/(48000.f*.75f);
        for(unsigned i=0;i<=N/2;i++){
            auto& z=bins[i];
            const float power=z.r*z.r+z.i*z.i;
            float& f=noise[i];
            if(!age)f=power;
            const float gain=std::sqrt(std::max(.25f,1.f-.75f*f/(power+1e-8f)));
            f+=a*((age<99?power:std::min(power,5.f*f+1.f))-f);
            z.r*=gain;z.i*=gain;
            if(i && i<N/2)bins[N-i]={z.r,-z.i};
        }
        ++age;
        fft(true);
        for(unsigned i=0;i<N;i++)ola[(pos+i)&mask]+=bins[i].r*window[i]*(.5f/N);
    }
public:
    void reset(){
        pos=age=0;
        std::memset(input,0,sizeof input);
        std::memset(ola,0,sizeof ola);
    }
    void process(const int16_t* stereo,int16_t* mono){
        for(int i=0;i<frames;i++){
            const float y=std::clamp(ola[pos],-32767.f,32767.f);
            mono[i]=int16_t(y+(y<0?-.5f:.5f));
            ola[pos]=0;
            input[pos]=stereo[2*i];
            pos=(pos+1)&mask;
            if(!(pos&(H-1)))block();
        }
    }
};
} // namespace crack
