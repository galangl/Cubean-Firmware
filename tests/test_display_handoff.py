"""Exercise the actual patched LVGL flush block with one-shot DMA completions.

This is a host race regression check, not an LCD/timing simulation. Extracting
the shipping block ensures that a drain-after-submit regression fails here.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "components/espressif__esp_lvgl_port/src/lvgl9/esp_lvgl_port_disp.c").read_text()
start = source.index("        if (lv_display_flush_is_last(drv)) {")
end = source.index("\n    } else {", start)
block = source[start:end]
harness = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#define CONFIG_IDF_TARGET_ESP32S31 1
#define ESP_IDF_VERSION_VAL(a,b,c) ((a)*10000+(b)*100+(c))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(6,1,1)
constexpr int portMAX_DELAY = -1;
struct Semaphore { bool token=false; } semaphore;
struct Context { Semaphore* trans_sem=&semaphore; void* panel_handle=nullptr; } context;
bool last=true, early=false, pending=false, submitted=false, completed=false;
int requests=0;
void complete() { assert(submitted); semaphore.token=true; pending=false; completed=true; }
bool lv_display_flush_is_last(void*) { return last; }
int lv_display_get_horizontal_resolution(void*) { return 800; }
int lv_display_get_vertical_resolution(void*) { return 480; }
int esp_lcd_panel_draw_bitmap(void*,int,int,int,int,uint8_t*) {
    assert(!semaphore.token); // A stale completion must be drained first.
    submitted=true; ++requests;
    if(early) complete(); else pending=true;
    return 0;
}
bool xSemaphoreTake(Semaphore* s,int timeout) {
    if(timeout==portMAX_DELAY && !s->token) {
        assert(pending); // Fails if a fast, one-shot completion was discarded.
        complete();
    }
    bool available=s->token; s->token=false; return available;
}
void flush() {
    auto* disp_ctx=&context; void* drv=nullptr; uint8_t* color_map=nullptr;
''' + block + r'''
}
int main() {
    for(bool immediate:{false,true}) for(bool stale:{false,true}) {
        early=immediate; last=true; pending=submitted=completed=false;
        semaphore.token=stale; flush();
        assert(submitted && completed && !pending && !semaphore.token);
    }
    last=false; submitted=completed=false; flush();
    assert(!submitted && !completed && requests==4);
    std::puts("PASS: shipping S31 flush block handles early/late completion, stale tokens and non-final flushes");
}
'''
harness = "#include <initializer_list>\n" + harness
with tempfile.TemporaryDirectory() as temp:
    cpp = Path(temp) / "handoff.cpp"
    exe = Path(temp) / "handoff"
    cpp.write_text(harness)
    subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True, env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
