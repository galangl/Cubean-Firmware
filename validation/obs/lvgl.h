#pragma once
#include <cstdint>
struct lv_display_t {};
struct lv_indev_t {};
struct lv_area_t {int x1,y1,x2,y2;};
using lv_display_flush_cb_t=void(*)(lv_display_t*,const lv_area_t*,uint8_t*);
inline lv_display_flush_cb_t callback;
inline void lv_display_set_flush_cb(lv_display_t*,lv_display_flush_cb_t cb){callback=cb;}
inline void lv_indev_wait_release(lv_indev_t*){}
inline int lv_indev_get_state(lv_indev_t*){return 0;}
constexpr int LV_INDEV_STATE_PRESSED=1,LV_DISPLAY_RENDER_MODE_DIRECT=2;
inline void lv_display_set_buffers(lv_display_t*,uint8_t*,uint8_t*,int,int){}
inline void lv_obj_invalidate(void*){}
inline void* lv_display_get_screen_active(lv_display_t*){return nullptr;}
inline bool lv_display_flush_is_last(lv_display_t*){return true;}
