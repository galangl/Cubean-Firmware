#pragma once
// Test-only stand-in for the orientation key; discarded writes simulate failed commits.
#include <cassert>
#include <cstring>
#include <cstdint>
using nvs_handle_t = int;
enum { ESP_OK=0, NVS_READONLY=1, NVS_READWRITE=2 };
namespace simulatedFlash {
inline int saved=-1, pending=-1, commits=0;
inline bool failCommit=false;
}
inline int nvs_open(const char *name,int mode,nvs_handle_t *out) {
    assert(!std::strcmp(name,"cubean"));
    *out=mode;
    return ESP_OK;
}
inline int nvs_get_u8(nvs_handle_t,const char *key,uint8_t *value) {
    assert(!std::strcmp(key,"flip180"));
    if(simulatedFlash::saved<0)return -1;
    *value=simulatedFlash::saved;
    return ESP_OK;
}
inline int nvs_set_u8(nvs_handle_t handle,const char *key,uint8_t value) {
    assert(handle==NVS_READWRITE&&!std::strcmp(key,"flip180"));
    simulatedFlash::pending=value;
    return ESP_OK;
}
inline int nvs_commit(nvs_handle_t) {
    if(simulatedFlash::failCommit)return -1;
    ++simulatedFlash::commits;
    simulatedFlash::saved=simulatedFlash::pending;
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t){simulatedFlash::pending=-1;}
