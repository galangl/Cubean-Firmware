# Validation — Cubean VIEWE S31 Full 0.9.0

December 11, 2026. All development checks used host simulations, local browsers and hardware-API shims. No physical screen/roaster was flashed or heated.

## Build and exact artifacts

ESP-IDF release/v6.1, version 6.1.1, commit `f055aa2808c74600d73215977dc53365f2b4010d`; preview target esp32s31; GCC 15.2.0; esptool 5.7.0. Compilation/link/partition checks passed. No compiler warnings in the final build log.

Application **3,134,336 bytes**, project `cubean_viewe_full`, version `0.9.0-viewe-full`, chip 32. Full merged image **3,265,408 bytes**, written at 0x0. App slots remain 6 MiB; about 50% is available. esptool validated checksum/digest. The packaging script checked every merged region byte for byte. SHA256SUMS.txt accompanies both images.

Pinned dependencies include VIEWE BSP 1.0.2, LVGL 9.5.0 and the bundled esp_lvgl_port handoff patch. Board code, partition CSV and the complete temperature Decoder match the starting Full 0.8.0 source. The new state machines and fractional slew accumulator intentionally change core control code; this release does not claim byte-identical control logic.

## Core and transport

**Nine native C++ suites** passed AddressSanitizer/UndefinedBehaviorSanitizer: parser/decoder, shared controls, fault recovery, preheat/controllers, network guards, retained restart trace, export, Roast Assist, structured assist protocol. LeakSanitizer was disabled for this runner.

Assist coverage includes local execution, manual pause and explicit resume, endpoint heat-off/cooling without a false DROP event, STOP/fault non-resumption, bounded inputs and revision conflicts, calibration cancellation/restoration/save/rollback, fractional slew at a 500 ms period, weak/flat/stale response rejection, and complete synthetic FOPDT calibration/verification for all three controller types. Additional synthetic gain/time/delay/noise combinations verify both supported results and explicit inconclusive failures. Verification never exceeds the reviewed test heat. Simulated models do not prove real thermal stability.

**Eight production-code shim suites** passed: NVS settings, preheat protocol, WebSocket handshake, diagnostics, display handoff, recovery, OTA handler and uploader. Settings checks cover migration, corrupt/future blobs, commit/open failures, staged profile retention and no restart of outputs. Flash durability and physical power-loss behavior are not simulated.

## Interface and reconnection

The actual LVGL source passed **52 theme/page combinations** (13 per theme), including pointer-driven 12-minute roasts, DROP, five-minute cooling across 50°C and 50 cooling cycles per theme. Graph/timer/milestones remained. New assist/calibration/preset pages fit 800×480; existing INFO hold, capybara motion, cat paw, sound callbacks, preheat and numeric editing were exercised. Host rendering is not a measurement of panel touch/frame latency.

**Seven browser suites** passed with the shipping HTML/JS: Roast Assist, general dashboard, resilience, preheat, sliders/shared control, layout editor and exact-image OTA. Covered four themes, 390 px layout, preview/stage/start/pause/resume, explicit empty-drum confirmations, settings/preset controls, history/network/diagnostics, 3,601 samples in bounded 240-sample pages, 1.6-second response latency, one in-flight poll, socket recovery and no command replay. On this host the full graph averaged 0.374 ms to draw (maximum 0.9 ms); this is not device/network performance. Detailed logs are under docs/v090.

## OTA

The production upload handler and browser were tested against the **exact 3,134,336-byte released application**. Checks passed for byte-for-byte delivery, partial reads/timeouts, busy/origin/size/chip/project/descriptor guards, STOP interruption, corruption and simulated flash/validation/boot-selection failures. Every tested failure retained the current boot target. Browser success waits for both the installed version and image hash. Actual Wi-Fi upload, flash writes, restart and rollback still require an idle test on the screen.

The USB helper points to the versioned full image at 0x0 with the ESP32-S31 ROM loader. Full 0.8.0 can upgrade by application OTA using its existing partition layout. New installs/Touch-MCP migration use the full USB package.

## Companion and learning

Windows 0.2.0: **134 passed, 7 skipped**. Pi 0.2.0: **121 passed, 1 skipped** on Linux x86_64/Python 3.12. Tests cover actual loopback HTTP/WebSocket/MCP clients, input and identity checks, uncertain writes/no retries, observation without actuator commands, boot separation, persistent evidence, immutable completed roasts, manual/gap/context rejection, exact-profile comparisons, bounded proposals, duplicate prevention, worse-candidate handling, model identification/refusal and taste separation. The shared review page also passed a browser test for all four themes, narrow layout, evidence/profile downloads and review/taste actions without actuator routes.

Skipped Windows cases: six Tk display tests and the optional native tunnel-client check. Skipped Pi case: optional ARM emulator runtime check. The original launcher/runtime binaries are retained; this release did not re-establish native Windows/ARM execution. The MCP SDK emitted one existing non-failing lifespan forward-reference warning per suite.

## Hardware work still needed

Cold telemetry and actual output checks, display/audio, SD on this PCB revision, real thermal calibration/loaded validation, Wi-Fi/BLE coexistence and OTA/power-loss recovery remain unverified on hardware. No autonomous real roast or physical calibration was run. The earlier DROP/COOL-off reset remains undiagnosed on the physical unit.

## Reproduce

Build with the pinned IDF checkout in START_HERE.md, then run tools/make_firmware.py. Host C++ tests link main/vendor/pid_v1/PID_v1.cpp; assist_protocol_test also links managed_components/espressif__cjson/cJSON/cJSON.c. Production shims are tests/*.py; pass the built app path to ota_handler_test.py. Browser tests use Node/Playwright and CHROMIUM_PATH; set CUBEAN_OTA_IMAGE for ota_browser_test.cjs. Build the LVGL harness from tests/ui_preview with LVGL_DIR pointing to LVGL 9.5.0. Companion Python tests use requirements-test.txt; review_web_test.cjs uses CUBEAN_TEST_PYTHON and CHROMIUM_PATH. Never point tests at a physical roaster.
