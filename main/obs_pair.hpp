#pragma once
#include <cstring>
#include <cstdint>
#include <algorithm>
namespace obs_pair {
// Match exactly one legacy personalization record, including across read boundaries.
template<class Read>
bool recover(Read read, size_t size, uint8_t *buf, uint8_t *dest) {
    uint8_t candidate[16]{};
    bool found=false;
    for (size_t pos=0; pos+32<=size; pos+=4096) {
        const size_t n=std::min<size_t>(4127,size-pos);
        if (!read(pos,buf,n)) return false;
        for (size_t i=0; i+32<=n; ++i) {
            if (buf[i]!='C'||std::memcmp(buf+i,"CUBEAN-LMK-SLOT:",16)) continue;
            const auto *v=buf+i+16;
            if (found || !std::memcmp(v,"UNPAIRED-000000",16)
                || std::all_of(v,v+16,[v](uint8_t b){return b==v[0];})) return false;
            std::memcpy(candidate,v,16);
            found=true;
        }
    }
    if (found) std::memcpy(dest,candidate,16);
    return found;
}
}
