#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <algorithm>
namespace fc_clip {
// Bounded preview for files written by the S31 recorder. No arbitrary paths,
// ranges or sample formats. The source file is never modified.
inline bool previewHeader(FILE* f,uint64_t bytes,unsigned sec,uint8_t (&h)[44],uint32_t& count){
    if(sec>3601 || bytes<=44 || bytes>44+3602000ULL*96 ||
       fread(h,1,44,f)!=44 || memcmp(h,"RIFF",4) ||
       memcmp(h+8,"WAVEfmt ",8) || memcmp(h+36,"data",4))return false;
    auto u32=[&](int i){return uint32_t(h[i]) | uint32_t(h[i+1])<<8 |
                                  uint32_t(h[i+2])<<16 | uint32_t(h[i+3])<<24;};
    if(u32(4)!=bytes-8 || u32(16)!=16 || u32(20)!=65537 || u32(24)!=48000 ||
       u32(28)!=96000 || u32(32)!=1048578 || u32(40)!=bytes-44 || (bytes&1))return false;
    const uint32_t offset=44+sec*96000;
    if(offset>=bytes || fseek(f,long(offset),SEEK_SET)!=0)return false;
    count=uint32_t(std::min<uint64_t>(960000,bytes-offset));
    for(unsigned k=0;k<4;k++){
        h[4+k]=uint8_t((count+36)>>(8*k));
        h[40+k]=uint8_t(count>>(8*k));
    }
    return true;
}
}
