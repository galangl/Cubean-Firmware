# Cubean VIEWE S31 Full 0.9.3 · COFFLOL RoastSense Pro

**Built and tested in software. No hardware flash, radio test or live roast.** Begin with the unheated Live check in [ROASTSENSE.md](ROASTSENSE.md). The VIEWE is the sole BLE client for the meter. The receiver is opt-in and records optical measurements only. It has no roaster command path. The BT decoder, PID, assist and safety logic, GPIO33/34, board, partition layout and dependency lock match Full 0.9.2. Build configuration was regenerated with the official v6.1.1 tag.

## Build and package checks

- SDK ESP-IDF v6.1.1 (051e4c4eb20346e043cdd47bc388fde75ff8af63), RISC-V GCC 15.2.0 (esp-15.2.0_20251204), esptool 5.7.0, ESP32-S31. Project cubean_viewe_full, app 0.9.3-viewe-full. 3,151,824 bytes of the 6,291,456-byte OTA slot. Checksum and validation hash valid. Bootloader, partitions and merged application bytes match the build. See docs/v093/image-info.txt.
- OTA file SHA-256: b368a23f5fde7f3fb87fab7f69d0186c6edd3850ab690025737dc5214b9d0715
- The production update handler accepted the complete image using simulated flash APIs. Guard and failure paths included interrupted/corrupt uploads, wrong chip/project, STOP, timeouts, flash errors, and boot selection. Chromium uploaded exact bytes to a simulated device, showed rejection and waited for version and hash before reporting success. The recovery uploader also passed its idle and rejection tests.

## Sensor and regression checks

- Protocol facts derived from the supplied COFFLOL Artisan 4.2.1 interface; no vendor binary is distributed. Synthetic frames tested both payload variants, every split of the longer frame, concatenation, prefix junk, invalid trailer, resynchronization, freshness, peak capture and clock alignment. A simulated GATT host ran the production client's discovery, subscription, live check, recording start/end, stale read, reconnect and timeout paths.
- Twelve C++ host test programs passed with ASan/UBSan (list under docs/v093). They cover sensor export, calibration, thermal fitting, preheat, core, faults, shared control, restart and networking. Additional Python tests passed for settings, display handoff, WebSocket handshake, SD recovery and JSON structure.
- 112 simulated LVGL cases passed across four themes and both orientations (pages 1, 18, 19, 21, 22, 23, 25–32). Examples in docs/v093 are synthetic renderings. Chromium exercised the meter view, narrow width, missing data, stale readings, session change, a 3,601-point graph, delayed and broken sockets, plus the existing Assist flow.
- A synthetic SD file from the firmware C++ writer went through Windows 0.2.3's importer and SQLite store: 101 original rows, 99 matched optical rows, no substitution at missing seconds 0 and 40. An older 601-row SD export imported without a color field.

## Reproduce

Build per START_HERE.md. For the host compiler flags and tool prerequisites see docs/v092/REPRODUCE.md. Use the **0.9.3** filenames and add tests/roastsense_test.cpp and tests/export_test.cpp to the host loop. Give both a temporary output JSON path. Run python tests/test_meter_link.py and node tests/meter_web_test.cjs with CHROMIUM_PATH set. See tests/ui_preview/README.md for the display renderer. All tests are local simulations. Confirm real meter pairing, reporting cadence, units, cold readings, LED/display stability and physical reboot separately.

The prior calibration release notes are archived at docs/v092/VALIDATION.md.
