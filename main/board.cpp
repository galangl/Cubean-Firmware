// VIEWE PLCM-UES31S043H800V480C-U, ESP32-S31 N16R16V.
#include "app.hpp"
#include "bsp/esp-bsp.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lvgl_port.h"
#include "esp_heap_caps.h"
#include "orientation.hpp"
#include "orientation_storage.hpp"
#include "crack_monitor.hpp"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "esp_log.h"
#include "freertos/task.h"

namespace {
cubean::PanelOrientation orientation;
static_assert(BSP_LCD_H_RES == cubean::PanelOrientation::width &&
              BSP_LCD_V_RES == cubean::PanelOrientation::height);
// Retain after first use so that reverting a 0° preview always succeeds.
uint8_t *logicalFrame = nullptr;
}

bool board_cast_copy(uint8_t *out) {
    if (!lvgl_port_lock(5)) return false;
    const bool ok = orientation.castCopy(out);
    lvgl_port_unlock();
    return ok;
}

bool board_flipped() { return orientation.flipped(); }

bool board_flip(bool flipped) {
    if (flipped && !logicalFrame) {
        logicalFrame = static_cast<uint8_t *>(heap_caps_aligned_alloc(
            64, cubean::PanelOrientation::bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!logicalFrame) return false;
    }
    orientation.set(flipped, logicalFrame);
    return true;
}

bool board_save_orientation() { return cubean::saveOrientation(board_flipped()); }

void board_init() {
    // VIEWE's documented ST7262 timing, not BSP 1.0.2's faster 22 MHz preset.
    // S31 can scan PSRAM directly. Avoid continuously copying full frames
    // through CPU bounce buffers while LVGL and the roaster are active.
    esp_lcd_rgb_panel_config_t cfg{};
    cfg.clk_src = LCD_CLK_SRC_DEFAULT;
    cfg.dma_burst_size = 128;
    cfg.data_width = 24;
    cfg.in_color_format = LCD_COLOR_FMT_RGB888;
    cfg.out_color_format = LCD_COLOR_FMT_RGB888;
    cfg.num_fbs = 2;
    cfg.bounce_buffer_size_px = 0;
    cfg.flags.fb_in_psram = true;
    cfg.de_gpio_num = BSP_LCD_DE;
    cfg.pclk_gpio_num = BSP_LCD_PCLK;
    cfg.vsync_gpio_num = BSP_LCD_VSYNC;
    cfg.hsync_gpio_num = BSP_LCD_HSYNC;
    cfg.disp_gpio_num = BSP_LCD_DISP;
    const gpio_num_t pins[] = {
        BSP_LCD_DATA0, BSP_LCD_DATA1, BSP_LCD_DATA2, BSP_LCD_DATA3,
        BSP_LCD_DATA4, BSP_LCD_DATA5, BSP_LCD_DATA6, BSP_LCD_DATA7,
        BSP_LCD_DATA8, BSP_LCD_DATA9, BSP_LCD_DATA10, BSP_LCD_DATA11,
        BSP_LCD_DATA12, BSP_LCD_DATA13, BSP_LCD_DATA14, BSP_LCD_DATA15,
        BSP_LCD_DATA16, BSP_LCD_DATA17, BSP_LCD_DATA18, BSP_LCD_DATA19,
        BSP_LCD_DATA20, BSP_LCD_DATA21, BSP_LCD_DATA22, BSP_LCD_DATA23,
    };
    std::copy(std::begin(pins), std::end(pins), cfg.data_gpio_nums);
    cfg.timings.pclk_hz = 18000000;
    cfg.timings.h_res = BSP_LCD_H_RES;
    cfg.timings.v_res = BSP_LCD_V_RES;
    cfg.timings.hsync_pulse_width = 1;
    cfg.timings.hsync_back_porch = 40;
    cfg.timings.hsync_front_porch = 20;
    cfg.timings.vsync_pulse_width = 1;
    cfg.timings.vsync_back_porch = 10;
    cfg.timings.vsync_front_porch = 5;
    cfg.timings.flags.pclk_active_neg = true;

    ESP_ERROR_CHECK(bsp_display_backlight_off());
    esp_lcd_panel_handle_t panel = nullptr;
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));

    lvgl_port_cfg_t port = ESP_LVGL_PORT_INIT_CONFIG();
    port.task_stack = 24576;
    port.task_affinity = 0;
    ESP_ERROR_CHECK(lvgl_port_init(&port));
    lvgl_port_display_cfg_t display{};
    display.panel_handle = panel;
    display.buffer_size = BSP_LCD_H_RES * BSP_LCD_V_RES;
    display.double_buffer = true;
    display.hres = BSP_LCD_H_RES;
    display.vres = BSP_LCD_V_RES;
    display.color_format = LV_COLOR_FORMAT_RGB888;
    display.flags.buff_spiram = true;
    display.flags.direct_mode = true;
    lvgl_port_display_rgb_cfg_t rgb{};
    rgb.flags.avoid_tearing = true;
    void *fb0 = nullptr, *fb1 = nullptr;
    ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(panel, 2, &fb0, &fb1));
    // Register both callbacks before the LVGL task can submit its first frame.
    ESP_ERROR_CHECK(lvgl_port_lock(0) ? ESP_OK : ESP_FAIL);
    lv_display_t *disp = lvgl_port_add_disp_rgb(&display, &rgb);
    ESP_ERROR_CHECK(disp ? ESP_OK : ESP_FAIL);
    esp_lcd_touch_handle_t touch = nullptr;
    ESP_ERROR_CHECK(bsp_touch_new(nullptr, &touch));
    lvgl_port_touch_cfg_t input{};
    input.disp = disp;
    input.handle = touch;
    auto *pointer = lvgl_port_add_touch(&input);
    ESP_ERROR_CHECK(pointer ? ESP_OK : ESP_FAIL);
    orientation.attach(disp, pointer, static_cast<uint8_t *>(fb0), static_cast<uint8_t *>(fb1),
                       lvgl_port_get_flush_cb());
    touch->config.process_coordinates = [](esp_lcd_touch_handle_t, uint16_t *x, uint16_t *y,
                                           uint16_t *, uint8_t *count, uint8_t) {
        if (*count) crack::touches.post(uint32_t(app_now()));
        orientation.mapPoints(x, y, *count);
    };
    if (cubean::loadOrientation() && !board_flip(true))
        ESP_LOGW("cubean", "Insufficient PSRAM for rotation; using normal orientation");
    lvgl_port_unlock();
}
void app_brightness() {
    ESP_ERROR_CHECK(bsp_display_brightness_set(brightness));
}
bool board_mount_sd() {
    // Supplied product specification: GPIO60. Later BSP: GPIO57.
    // Select one explicitly for the PCB; never probe both pins.
    const int power = CONFIG_CUBEAN_SD_POWER_GPIO;
    if (power >= 0) {
        gpio_config_t config{};
        config.pin_bit_mask = 1ULL << power;
        config.mode = GPIO_MODE_OUTPUT;
        if (gpio_config(&config) != ESP_OK) return false;
        gpio_set_level(gpio_num_t(power), 0);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = GPIO_NUM_24; slot.cmd = GPIO_NUM_25;
    slot.d0 = GPIO_NUM_20; slot.d1 = GPIO_NUM_21;
    slot.d2 = GPIO_NUM_22; slot.d3 = GPIO_NUM_23;
    slot.cd = SDMMC_SLOT_NO_CD; slot.wp = SDMMC_SLOT_NO_WP;
    slot.flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t mount{};
    mount.format_if_mount_failed = false;
    mount.max_files = 7; // Optional roast WAV + timing CSV.
    mount.allocation_unit_size = 16384;
    sdmmc_card_t *card = nullptr;
    const esp_err_t result = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mount, &card);
    if (result != ESP_OK) ESP_LOGW("cubean", "SD unavailable: %s", esp_err_to_name(result));
    return result == ESP_OK;
}
void board_run_ui() {
    ESP_ERROR_CHECK(lvgl_port_lock(0) ? ESP_OK : ESP_FAIL);
    ui_start();
    lvgl_port_unlock();
    app_brightness();
}

bool board_native_copy(uint8_t *out, bool &flip) {
    if (!lvgl_port_lock(5)) return false;
    const bool ok = orientation.nativeCopy(out,flip);
    lvgl_port_unlock();
    return ok;
}
