#pragma once
#include <cstdint>

namespace crack {
// Mirrored by the UI task under coreMutex. The radio packet has a signed
// differential pressure, but no zero/calibration flag. Never use it as flow.
struct Pressure {
    static constexpr int unknown=9999;
    uint64_t received=0;
    int pa=unknown;
    int read(uint64_t now,uint64_t started)const{
        if(!received || received<started || now<received || now-received>=450 ||
           pa < -2000 || pa>2000)return unknown;
        return pa;
    }
};
inline Pressure pressure;
}
