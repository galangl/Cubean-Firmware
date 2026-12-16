# Cubean VIEWE S31 Full 0.9.4 · verification

ESP-IDF v6.1.1 / ESP32-S31 chip ID 32. Verified image checksum, appended digest, project and version, merged offsets and exact OTA application. App: 3,180,624 bytes. SHA-256 5b2b876dfa096417ba5270346239b5df5ce73eba3b0d187a75c9e5f949628e9d. See docs/v094 for logs.

- Production OTA handler and browser exercised the actual image with simulated flash, including failed uploads and delayed restart confirmation.
- Browser: Roast Assist, pause/resume, WebSocket reconnect, meter and storage. 24 LVGL simulator cases: themes 0–3, orientations 0/180, pages 32–34.
- Control core, decoder, PID/ADRC, calibration, assist logic, GPIO and partitions match 0.9.3 source hashes.

## Cross-system verification

The unmodified 24,281-byte Cubean schema 2 Antigua La Folie example was uploaded and downloaded through the actual MCP Streamable HTTP interface, the Windows review service, and the Wi-Fi UI in Chromium. In this test the firmware's production C++ file handlers ran on a host filesystem behind simulated ESP HTTP and WebSocket interfaces. The test used temporary storage and synthetic live readings. No roaster controls, real tunnel or physical hardware were used.

- The original 498 readings (0 to 497 s) and bytes round-tripped exactly. SHA-256 740b327060ba84f957460a17a2cb673a509e127ca062e83429ca340dd0a1d937. No history, learning or control writes. Duplicate case-insensitive names are idempotent for identical contents, rejected otherwise.
- Web and MCP profiles agree, preserving both sides of each heat/fan change, milestones and the minimum temperature. 64 points, measured worst-case interpolation difference 0.875 °C. A simulated BT of 161 °C at elapsed second 236 compared as +1 °C. No draft was staged and no roast started.
- Verified missing SD card, slow/truncated input, stale boot ID, name traversal, malformed input, cross-origin denial, idle-state changes, 512 KiB and 100-file boundaries, temporary file collision and generic JSON storage. ASan/UBSan enabled (leak detection disabled under sandbox tracing).
- Real hardware still needs a supervised cold check: on an idle VIEWE with SD card, upload a known file, verify download, check the graph overlay, restart idle and verify the file persists. Check the refreshed MCP tools against the chosen screen. Hardware flash, SD timing, wireless conditions, Windows tray, native credentials and real roast behavior were not tested.

For workflows and limits, see ROAST_FILES.md at the package root.

## Reproduction after ESP-IDF build

From the firmware source root, using a host compiler:

    gcc -O1 -g -fsanitize=address,undefined -c managed_components/espressif__cjson/cJSON/cJSON.c -o build/json.o
    g++ -O1 -g -std=c++17 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie -I main -I managed_components/espressif__cjson/cJSON tests/roast_files_host.cpp main/vendor/pid_v1/PID_v1.cpp build/json.o -o build/rf-host
    ASAN_OPTIONS=detect_leaks=0 python tests/roast_files_check.py build/rf-host
    python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.9.4_ota.bin

The storage test takes an optional second argument pointing at the original Antigua JSON. The user file is not bundled. See tests/ui_preview/README.md for the display harness; 33 tests Roast Files and 34 returns to Connect.
