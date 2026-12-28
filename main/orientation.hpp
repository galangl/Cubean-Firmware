#pragma once
#include "lvgl.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace cubean {
// One RGB888 panel. LVGL stays at logical 800x480, including for hit testing.
// The IDF RGB driver ignores mirror flags when given its own DMA buffers.
class PanelOrientation {
public:
    static constexpr int width = 800, height = 480, bytes = width * height * 3;

    // Call with the LVGL lock held, before the first refresh (FB0 is scanning).
    void attach(lv_display_t *display, lv_indev_t *touch, uint8_t *fb0, uint8_t *fb1,
                lv_display_flush_cb_t submit) {
        display_ = display;
        touch_ = touch;
        front_ = fb0;
        back_ = fb1;
        submit_ = submit;
        instance_ = this;
        lv_display_set_flush_cb(display, flush);
    }

    bool flipped() const { return flipped_; }

    // Caller holds LVGL lock; copy only the stable, submitted front buffer.
    bool nativeCopy(uint8_t *out, bool &flip) const {
        if (!front_ || switching_ || !ready_) return false;
        std::memcpy(out, front_, bytes);
        flip = flipped_;
        return true;
    }

    bool castCopy(uint8_t *out) const {
        if (!front_ || switching_ || !ready_) return false;
        for (int y=0; y<height/2; ++y) for (int x=0; x<width/2; ++x) {
            const int p = flipped_ ? (height-1-2*y)*width + width-1-2*x : (2*y)*width+2*x;
            std::memcpy(out+3*(y*(width/2)+x), front_+3*p, 3);
        }
        return true;
    }

    // Transform GT911 contacts before LVGL receives pointer and gesture data.
    // Releases carry no new coordinates and must not rotate the last point again.
    void mapPoints(uint16_t *x, uint16_t *y, uint8_t count) const {
        for (uint8_t i = 0; i < count; ++i) {
            if (switching_ || x[i] >= width || y[i] >= height) {
                lv_indev_wait_release(touch_);
                x[i] = y[i] = 0;
            } else if (flipped_) {
                x[i] = width - 1 - x[i];
                y[i] = height - 1 - y[i];
            }
        }
    }

    // Between refreshes, never from the input or flush callback. A single
    // logical canvas is needed only at 180 degrees; 0 uses native direct DMA.
    void set(bool flip, uint8_t *canvas) {
        if (flipped_ == flip) return;
        if (lv_indev_get_state(touch_) == LV_INDEV_STATE_PRESSED)
            lv_indev_wait_release(touch_);
        flipped_ = flip;
        switching_ = true;
        dirty_.fill(0);
        previous_.fill(allColumns);
        lv_display_set_buffers(display_, flip ? canvas : back_, flip ? nullptr : front_,
                               bytes, LV_DISPLAY_RENDER_MODE_DIRECT);
        lv_obj_invalidate(lv_display_get_screen_active(display_));
    }

private:
    // De-duplicate invalidated areas with a bounded tile map. Because the two
    // physical buffers alternate, the next back buffer also needs the previous
    // frame's edits. Both sets are copied from the latest logical canvas.
    static constexpr int tileW = 32, tileH = 8;
    static_assert(width % tileW == 0 && height % tileH == 0 && width / tileW < 32);
    static constexpr uint32_t allColumns = (1u << (width / tileW)) - 1;
    using Damage = std::array<uint32_t, height / tileH>;
    Damage dirty_{}, previous_{};
    lv_display_t *display_ = nullptr;
    lv_indev_t *touch_ = nullptr;
    uint8_t *front_ = nullptr, *back_ = nullptr;
    lv_display_flush_cb_t submit_ = nullptr;
    bool flipped_ = false, switching_ = false, ready_ = false;
    static inline PanelOrientation *instance_ = nullptr;

    void mark(const lv_area_t &area) {
        const int x1 = std::max(0, int(area.x1)), x2 = std::min(width - 1, int(area.x2));
        const int y1 = std::max(0, int(area.y1)), y2 = std::min(height - 1, int(area.y2));
        if (x1 > x2 || y1 > y2) return;
        const uint32_t bits = (1u << (x2 / tileW + 1)) - (1u << (x1 / tileW));
        for (int row = y1 / tileH; row <= y2 / tileH; ++row) dirty_[row] |= bits;
    }

    void rotate(const uint8_t *canvas) {
        for (int row = 0; row < height / tileH; ++row) {
            uint32_t cols = dirty_[row] | previous_[row];
            if (!cols) continue;
            for (int y = row * tileH; y < (row + 1) * tileH; ++y) {
                for (uint32_t remaining = cols; remaining; remaining &= remaining - 1) {
                    const int start = y * width + __builtin_ctz(remaining) * tileW;
                    const uint8_t *src = canvas + 3 * start;
                    uint8_t *dst = back_ + bytes - 3 * start;
                    for (int i = 0; i < tileW; ++i) {
                        dst -= 3;
                        std::memcpy(dst, src, 3);  // reverse pixels, keep channel order
                        src += 3;
                    }
                }
            }
        }
        previous_ = dirty_;
        dirty_.fill(0);
    }

    static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *pixels) {
        auto &panel = *instance_;
        const bool last = lv_display_flush_is_last(d);
        if (panel.flipped_) {
            panel.mark(*a);
            if (last) panel.rotate(pixels);
            pixels = panel.back_;
        }
        // The S31 port submits exactly once per refresh and waits for the
        // hardware link switch before releasing the previously visible buffer.
        panel.submit_(d, a, pixels);
        if (last) {
            std::swap(panel.front_, panel.back_);
            panel.switching_ = false;
            panel.ready_ = true;
        }
    }

};
} // namespace cubean
