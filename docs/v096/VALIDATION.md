# Cubean VIEWE S31 Full 0.9.6 · verification

14 December 2026 · PLCM-UES31S043H800V480C-U · ESP32-S31 · ESP-IDF 6.1.1

**Update from 0.9.4:** Wait for the roaster to cool completely and all outputs to be off. Choose Standalone on the touchscreen, disconnect Cubean Connect, and use one dashboard tab. In Update, upload only Cubean_VIEWE_S31_Full_v0.9.6_ota.bin and leave power connected. Skip 0.9.5. After restart, refresh and verify 0.9.6-viewe-full. If the version returns to 0.9.4 or there is a panic, use Update → Download restart report before retrying or cycling power. Do not force the failed version by USB.

**Evidence:** The previous report recorded 0.9.5 running before a panic. Its last checkpoint was Network initialization at 270 ms. The next boot was 0.9.4. No backtrace identifies a specific failed call. The recorded 0.9.4 heap values do not measure the failed boot.

**Changes:** HiBean status sharing uses the existing BLE worker. The graph history uses a single allocation that can use PSRAM. Fixed internal BSS decreased by 57,592 bytes; this is not a measurement of free heap. Diagnostics use less stack; startup, BLE callbacks, HTTP and reboot tasks have more stack space. Early boot adds finer restart checkpoints. Pending updates keep heat inhibited until server setup and live control and display checks pass and the image is marked valid. Rollback remains enabled. Partition layout, board pins, controller and Roast Assist algorithms are unchanged.

| Check | Result |
| --- | --- |
| [Image inspection](docs/v096/image-info.txt) | PASS. OTA 3,199,504 bytes; full 3,330,576. Application descriptor, image hash, dashboard and application bytes in the merged image checked. |
| [0.9.4 handler](docs/v096/ota-from094.txt) and [browser](docs/v096/ota-browser094.txt) | PASS. The 0.9.6 image was accepted byte for byte by the older updater with simulated hardware. Interrupted and rejected uploads retained the old image. |
| [0.9.6 handler](docs/v096/ota-handler.txt) and [browser](docs/v096/ota-browser.txt) | PASS. Upload, failure cases and post-restart version and hash checks. |
| [Boot checks](docs/v096/boot_gate_test.txt) | PASS. Healthy pending boot, ordinary boot, UI or control stalls, server failure, validity failure, heat inhibit and STOP. |
| [VIEWE UI](docs/v096/ui.txt) | 80/80 LVGL simulations. Four themes, two orientations, ten scenarios each. |
| [Host tests](docs/v096/) | 20 regression suites passed including HiBean, shared control, thermal limits, preheat, faults, calibration, RoastSense and diagnostics. |
| Compiler stack usage [before](docs/v096/stack-095.txt) / [after](docs/v096/stack-096.txt) | Diagnostic sampling frame: 1,440 → 800 bytes. Not a live task high-water measurement. |

OTA SHA-256: `1e01f2bf8c84a9c8ce8af0d2e473dd7ca22ccbd4eccb6506b2daf96c1066b96e`.

Tests did not flash a physical controller or exercise live heating, radio or app behavior. Verify stable BT and fan changes from both ends with heat off before a supervised roast. [Feature guide](HIBEAN_AND_PREHEAT.md). Older docs folders are historical.

## Reproduction after ESP-IDF build

From the firmware source root, using a host compiler:

    gcc -O1 -g -fsanitize=address,undefined -c managed_components/espressif__cjson/cJSON/cJSON.c -o build/json.o
    g++ -O1 -g -std=c++17 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie -I main -I managed_components/espressif__cjson/cJSON tests/roast_files_host.cpp main/vendor/pid_v1/PID_v1.cpp build/json.o -o build/rf-host
    ASAN_OPTIONS=detect_leaks=0 python tests/roast_files_check.py build/rf-host
    python tests/boot_gate_test.py
    python tests/hibean_link_test.py
    python tests/preheat_protocol_test.py
    python tests/control_settings_test.py
    g++ -std=c++17 -I main tests/hibean_test.cpp main/vendor/pid_v1/PID_v1.cpp -o build/shared-check
    ./build/shared-check
    g++ -std=c++17 -I main tests/fast_preheat_test.cpp main/vendor/pid_v1/PID_v1.cpp -o build/heat-check
    ./build/heat-check
    node tests/preheat_web_test.cjs
    python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.9.6_ota.bin

The storage test takes an optional second argument pointing at the original Antigua JSON. The user file is not bundled. See tests/ui_preview/README.md for the display harness; 33 tests Roast Files and 34 returns to Connect.
