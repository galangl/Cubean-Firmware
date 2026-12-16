#pragma once
#include "nvs.h"

namespace cubean {
// A missing value (first boot or upgrade) and any unsupported value mean 0°.
// Do not change the layout of existing user, PID or Roast Assist data.
inline bool loadOrientation() {
    nvs_handle_t handle;
    if (nvs_open("cubean", NVS_READONLY, &handle) != ESP_OK) return false;
    uint8_t value = 0;
    const bool ok = nvs_get_u8(handle, "flip180", &value) == ESP_OK;
    nvs_close(handle);
    return ok && value == 1;
}

inline bool saveOrientation(bool flipped) {
    nvs_handle_t handle;
    if (nvs_open("cubean", NVS_READWRITE, &handle) != ESP_OK) return false;
    const uint8_t value = flipped ? 1 : 0;
    uint8_t check = 0xff;
    const bool ok = nvs_set_u8(handle, "flip180", value) == ESP_OK &&
                    nvs_commit(handle) == ESP_OK &&
                    nvs_get_u8(handle, "flip180", &check) == ESP_OK && check == value;
    nvs_close(handle);
    return ok;
}
} // namespace cubean
