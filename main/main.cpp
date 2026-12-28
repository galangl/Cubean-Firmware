#include "app.hpp"
#include "esp_log.h"
#include "nvs_flash.h"

extern "C" void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_NONE);
    diagnostics_boot();
    ESP_ERROR_CHECK(nvs_flash_init());
    diagnostics_load();
    boot_begin();
    diagnostics_note("Display initialization");
    extern void obs_restore_chute();
    obs_restore_chute();
    board_init();
    runtime_start();
    boot_checkpoint("Bluetooth initialization");
    ble_start();
    boot_checkpoint("Audio initialization");
    audio_start();
    boot_checkpoint("Display first render");
    board_run_ui();
    boot_checkpoint("Network initialization");
    network_start();
}
