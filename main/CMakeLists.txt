idf_component_register(SRCS "main.cpp" "board.cpp" "runtime.cpp" "probe_log.cpp" "ble.cpp" "roastsense.cpp" "ui.cpp" "audio.cpp" "network.cpp" "diagnostics.cpp" "vendor/pid_v1/PID_v1.cpp"
 PRIV_REQUIRES viewesmart__bsp_ues31s043h800v480c_u esp_lcd esp_lvgl_port lvgl__lvgl esp_timer esp_driver_uart nvs_flash bt espressif__cjson esp_codec_dev esp_wifi esp_netif esp_event esp_http_server app_update bootloader_support esp_partition fatfs sdmmc esp_driver_sdmmc esp_driver_gpio
 INCLUDE_DIRS "."
 EMBED_TXTFILES "web/index.html" "web/layout.js")
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
