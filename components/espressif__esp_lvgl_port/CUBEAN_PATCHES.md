# Cubean S31 display integration changes

Base: Espressif esp_lvgl_port 2.9.3, registry source commit
5ab09d5dce729c48297fd62beb820808db54765d, components/esp_lvgl_port.
License: Apache-2.0; original notices and license.txt are retained.
This project modifies `src/lvgl9/esp_lvgl_port_disp.c` and `include/esp_lvgl_port_disp.h`.
In 0.9.1 the port exposes `lvgl_port_get_flush_cb()` for LVGL 9. This lets
the display mapper in `main/orientation.hpp` call the original blocking flush
function for both orientations without depending on private LVGL fields.

For ESP32-S31 with IDF >= 6.0:

1. With RGB anti-tearing enabled, subscribe to `on_frame_buf_complete` even
   without bounce buffers. IDF's S31 GDMA link-switch event identifies when the
   old framebuffer may be reused; VSYNC alone can arrive while DMA has prefetched
   the old buffer for another frame.
2. Begin drawing in FB1, since IDF initially scans FB0.
3. Drain any stale completion token BEFORE submitting a framebuffer, then wait
   for its completion. Draining after submission can discard a fast one-shot
   completion and leave the UI waiting indefinitely.

The changes are conditional on the target/version; this project is only built
and supported for the stated VIEWE S31 board. No changes to the LVGL 8 backend.
The main manifest's local override keeps this patch in reproducible builds.

`tests/test_display_handoff.py` extracts the actual shipping flush block and
exercises completion before/after the draw call returns, with and without a
stale token, plus a non-final flush. This is not a hardware DMA simulation.

Primary implementation references:
- https://github.com/espressif/esp-bsp/tree/5ab09d5dce729c48297fd62beb820808db54765d/components/esp_lvgl_port
- https://github.com/espressif/esp-idf/blob/1c8a2feb8132737d08425a00a05b729c861c32e6/components/esp_lcd/rgb/esp_lcd_panel_rgb.c
- https://github.com/VIEWESMART/PLCM-UES31S043H800V480C-U
