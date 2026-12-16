# Cubean VIEWE S31 Full 0.9.5 · verification

**14 December 2026** • Built for PLCM-UES31S043H800V480C-U (ESP32-S31) with ESP-IDF 6.1.1. No physical appliance, app, radio, SD card or flash was operated in these tests.

[Setup and first trial](HIBEAN_AND_PREHEAT.md) · [All individual test logs and previews](docs/v095/)

| Check | Result |
| --- | --- |
| IDF application and full image | PASS. OTA 3,198,560 bytes of 6,291,456; full 3,329,632. Chip ID, project, version, partition offsets, esptool checksum, hash and embedded dashboard verified. |
| [OTA handler](docs/v095/ota-handler.txt) and [browser](docs/v095/ota-browser.txt) | PASS. Production code and actual final bytes, simulated flash, boot, HTTP and reboot. Failure cases retain old firmware. |
| [BLE callbacks](docs/v095/hibean_link_test.txt) and [control transitions](docs/v095/hibean_test.txt) | PASS. 23-byte MTU split replies, stock and polling paths, touch/web changes, watchdog, stale edit rejection, separate meter disconnect, unfinished and completed batches, cooling, SD queue and next CHARGE. |
| [Ramp models](docs/v095/fast_preheat_test.txt) | PASS. Cubean and PID_v1 × 3 gains × 3 delays. From 25°C to 200°C, 80% limit and 10 points/s, 15 s in ±2°C before starting a 180 s countdown. READY in 108–178 s, highest BT 202.17°C. Not a prediction for an actual Cubean. |
| [Thermal test method](tests/fast_preheat_test.cpp) | First-order plant; 1 s steps, time constant 100 s, gains 3/4/5 °C per percentage point, delays 0/3/8 s. Separate warm restart, ceiling, telemetry, over-temperature, expiry, manual CHARGE and invalid requests. Fast ADRC not characterized. |
| [VIEWE UI](docs/v095/ui.txt) | 80/80 LVGL runs. Four themes, two orientations, ten scenarios each: 1, 3, 12, 23, 30, 32, 33, 35, 36, 37. Includes restart, cooling, hold, and editing the ceiling without heat. |
| [Dashboard](docs/v095/preheat_web_test.txt) | PASS. Desktop/phone preheat and restart, countdown controls, custom TC4 download and command/column checks. Also tested sliders, layout, meter, Assist, slow link and reconnect. |
| Regression tests | PASS. Temperature parser, faults, shared control, WebSockets, settings restore, diagnostics, RoastSense and storage, normal PID/ADRC preheat, Artisan export, Assist, calibration and thermal identification. No change to the temperature decoder, pin assignment or partition layout. |

OTA SHA-256: 3dadbd8358f049de5730a2a1c32394e0156651661917b4f94e6724146e18ba68. Application ELF hash starts 9731814e1. See [image-info](docs/v095/image-info.txt) and firmware/SHA256SUMS.txt.

Required on-device checks: confirm the displayed version and stable BT, test fan changes both ways with heat off, verify the app updates its display, then separately observe a supervised trial. No live thermal tuning or slider verification was performed. An active HiBean heat loss still stops heat; do not simulate a disconnect with a hot roaster to reproduce the test.

## Reproduction after ESP-IDF build

From the firmware source root, using a host compiler:

    gcc -O1 -g -fsanitize=address,undefined -c managed_components/espressif__cjson/cJSON/cJSON.c -o build/json.o
    g++ -O1 -g -std=c++17 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie -I main -I managed_components/espressif__cjson/cJSON tests/roast_files_host.cpp main/vendor/pid_v1/PID_v1.cpp build/json.o -o build/rf-host
    ASAN_OPTIONS=detect_leaks=0 python tests/roast_files_check.py build/rf-host
    python tests/hibean_link_test.py
    python tests/preheat_protocol_test.py
    python tests/control_settings_test.py
    g++ -std=c++17 -I main tests/hibean_test.cpp main/vendor/pid_v1/PID_v1.cpp -o build/shared-check
    ./build/shared-check
    g++ -std=c++17 -I main tests/fast_preheat_test.cpp main/vendor/pid_v1/PID_v1.cpp -o build/heat-check
    ./build/heat-check
    node tests/preheat_web_test.cjs
    python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.9.5_ota.bin

The storage test takes an optional second argument pointing at the original Antigua JSON. The user file is not bundled. See tests/ui_preview/README.md for the display harness; 33 tests Roast Files and 34 returns to Connect.
