#pragma once
#include "crack_detector.hpp"
#include <cstring>

namespace crack {
// Streaming light subtraction: 48 kHz, 512-point sqrt-Hann, 128-sample hop.
// All state lives on the audio worker's static Mic, never on its small stack.
// Output is delayed by exactly 512 samples. Zero-pad startup, no lookahead.
class LightSpectrum {
    static constexpr unsigned N=512,H=128,mask=N-1,M=N/2;
    struct Complex {float r,i;};
    // Real input: a 256-point complex FFT of even/odd samples plus one split
    // pass gives the same 257 bins as a 512-point complex FFT.
    Complex bins[M+1],w[M];
    float window[N],noise[M+1],ola[N];
    int16_t input[N];
    uint8_t rev[M];
    unsigned pos=0,age=0;
    bool initialized=false;
    void init(){
        for(unsigned i=0;i<M;i++){
            unsigned v=0;
            for(unsigned k=i,n=M;n>1;n>>=1,k>>=1)v=(v<<1)|(k&1u);
            rev[i]=uint8_t(v);
            const float a=-6.28318530718f*i/N;
            w[i]={std::cos(a),std::sin(a)};
        }
        for(unsigned i=0;i<N;i++)window[i]=std::sin(3.14159265359f*i/N);
        initialized=true;
    }
    void fft(bool inverse){
        for(unsigned i=0;i<M;i++)if(i<rev[i])std::swap(bins[i],bins[rev[i]]);
        for(unsigned half=1;half<M;half*=2){
            const unsigned step=N/(half*2);
            for(unsigned j=0;j<half;j++){
                const float cr=w[j*step].r,ci=inverse?-w[j*step].i:w[j*step].i;
                for(unsigned i=j;i<M;i+=2*half){
                    const auto x=bins[i],y=bins[i+half];
                    const float r=cr*y.r-ci*y.i,q=cr*y.i+ci*y.r;
                    bins[i]={x.r+r,x.i+q};
                    bins[i+half]={x.r-r,x.i-q};
                }
            }
        }
    }
    // Packed spectrum <-> bins 0..M of the real signal, in place.
    void split(){
        const auto z=bins[0];
        bins[0]={z.r+z.i,0};bins[M]={z.r-z.i,0};
        for(unsigned k=1;k<=M/2;k++){
            const auto a=bins[k],b=bins[M-k];
            const float er=.5f*(a.r+b.r),ei=.5f*(a.i-b.i),dr=.5f*(a.i+b.i),di=-.5f*(a.r-b.r);
            const float r=w[k].r*dr-w[k].i*di,q=w[k].r*di+w[k].i*dr;
            bins[k]={er+r,ei+q};bins[M-k]={er-r,q-ei};
        }
    }
    void merge(){
        const float dc=bins[0].r,ny=bins[M].r;
        bins[0]={.5f*(dc+ny),.5f*(dc-ny)};
        for(unsigned k=1;k<=M/2;k++){
            const auto a=bins[k],b=bins[M-k];
            const float er=.5f*(a.r+b.r),ei=.5f*(a.i-b.i),dr=.5f*(a.r-b.r),di=.5f*(a.i+b.i);
            const float r=w[k].r*dr+w[k].i*di,q=w[k].r*di-w[k].i*dr;
            bins[k]={er-q,ei+r};bins[M-k]={er+q,r-ei};
        }
    }
    void block(){
        if(!initialized)init();
        for(unsigned i=0;i<M;i++)
            bins[i]={input[(pos+2*i)&mask]*window[2*i],input[(pos+2*i+1)&mask]*window[2*i+1]};
        fft(false);split();
        const float a=age<100?1.f/(age+1):H/(48000.f*.75f);
        for(unsigned i=0;i<=M;i++){
            auto& z=bins[i];
            const float power=z.r*z.r+z.i*z.i;
            float& f=noise[i];
            if(!age)f=power;
            const float gain=std::sqrt(std::max(.25f,1.f-.75f*f/(power+1e-8f)));
            f+=a*((age<99?power:std::min(power,5.f*f+1.f))-f);
            z.r*=gain;z.i*=gain;
        }
        ++age;
        merge();fft(true);
        constexpr float scale=.5f/M;
        for(unsigned i=0;i<M;i++){
            ola[(pos+2*i)&mask]+=bins[i].r*window[2*i]*scale;
            ola[(pos+2*i+1)&mask]+=bins[i].i*window[2*i+1]*scale;
        }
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
