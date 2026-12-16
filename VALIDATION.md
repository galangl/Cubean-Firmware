# Testing the 78–80 °C transition on VIEWE S31 Full v0.11.1

This development build is for **VIEWE PLCM-UES31S043H800V480C-U**. All validation was offline. A physical S31, roaster, probes, SD card, power supply, network, reboot and recovery were not exercised. Confirm the cold readings and idle behavior before a supervised comparison. Keep the roaster outputs off during the probe test.

## What changed

In v0.11.0 the automatic Atom S3 Lite decoder waited for two packets to confirm a low/high curve change. During that wait, the first packet from the new range could go through the previous curve. The input rate limit and smoothing reduced the size of that error, but BT could still turn briefly in the wrong direction. The controller calculates rate of rise (RoR) from BT measurements 15 seconds apart, so a brief reversal can also disturb the graph later.

The [updated decoder](main/core.hpp) still reads the third and fourth bytes of a checksum-valid 11-byte FE EF packet. It uses the existing calibration curves, requests high at 80 °C and low at 78 °C, and retains two confirmations and the 1.5-second switch interval. In automatic mode the following rules apply.

- For a fresh reading near the transition, use the newly plausible curve immediately if the prior BT is 75–83 °C, that curve is within 3 °C and the other is more than 16 °C away. The confirmed state can lag this choice by a packet.
- When switching to high, reduce a downward mismatch by 70%, capped at 1 °C. This term expires after 3 seconds or a 1 °C change in the unadjusted curve, whichever comes first. It never projects a temperature rise.
- When switching to low, allow for the recent downward trend. This term can subtract up to 1.5 °C before filtering and expires after 12 seconds or 4 °C of movement. Both adjustments can only shrink. They clear on a return switch, loss of continuity, invalid input or travel outside the transition region.
- One valid but implausible downward reading near the rising switch can hold the preceding filtered value for a frame. The guard has a three-second cooldown. The test includes the observed raw count 2227. An invalid ADC word still takes the original fault path.
- The first valid sample now starts the rate-limit clock. Frames with the same timestamp cannot advance the filter multiple times. The input limit remains 4 °C/s before the 0.30 exponential smoothing step.

The change is in the live BT path. Automatic control can react to that BT even though heater and airflow logic, PID, ADRC, command encoding, and the RoR calculation were unchanged. The PT100 is only for comparison. The explicit panel curves were retained. This release does not apply an oven-air calibration offset, change behavior specifically at 125 °C or resolve earlier restart reports.

## Replaying five comparison files

The [sampled replay](docs/v0111/replay.txt) includes 2,040 valid NTC readings and 2,023 paired references. Each decoder began with the same first recorded temperature and range, then used raw packets and their receive times. The PT100 was used only to evaluate the result. The updated output moved in the PT100's direction on **six of six** recorded switch intervals. The two files without a switch gave identical output from the two replays.

| Example from the 472-row file | PT100 change | Recorded S31 change | v0.11.1 sampled replay |
| --- | ---: | ---: | ---: |
| Cooling, samples 260–261 | −0.034 °C | +0.221 °C | −0.153 °C |
| Warming, samples 383–384 | +0.378 °C | −0.047 °C | +0.307 °C |

The original logs saved about one packet per second. Missing packets and the roaster's reaction to a different request time cannot be reconstructed. Even the baseline replay differs from the recorded screen for this reason. Direction at a switch does not establish absolute accuracy, and the smallest reference changes may include measurement noise. The supplied runs informed development. Independent data are still needed.

## Simulated ramps and RoR

[96 sweeps](tests/range_switch_test.cpp) exercised the production decoder at 300 ms intervals, in both directions with four slopes, four response delays and three assumed differences between curves. They passed the limits for switch count, movement, recovery and bounded corrections. A separate [RoR comparison](docs/v0111/compare_ror.txt) shifted the one-second sampling clock to three positions for 288 cases. It used the production 15-second calculation and compared 37 readings per case around a constant ramp. The low curve had a simulated excess of 0, 0.5 or 1 °C near the transition. These assumptions are stress tests, not fitted sensor offsets.

| Simulated metric in °C/min | v0.11.0 | v0.11.1 |
| --- | ---: | ---: |
| Mean largest one-second change in RoR, heating | 2.169 | 0.982 |
| Mean largest one-second change in RoR, cooling | 2.018 | 0.273 |
| Mean absolute RoR error, heating | 0.624 | 0.622 |
| Mean absolute RoR error, cooling | 0.564 | 0.210 |

The simulated switch became smoother on average. Mean absolute RoR error improved in 193 cases and increased in 95 heating cases, by at most 0.136 °C/min per run. The largest residual one-second reversal on heating was 0.122 °C. This is why a physical comparison in both directions still matters.

## Other checks

| Check | Result |
| --- | --- |
| [16 C++ tests](docs/v0111/range_suite.txt) | Passed with AddressSanitizer and UndefinedBehaviorSanitizer. Includes invalid input, fault shutdown, reversal, gaps, 2,401 upper-curve checks and controller regression tests. Some tests deliberately reject a bad calibration. |
| [Probe worker](docs/v0111/probe_host_test.txt) | Simulated SPI, timing, SD and HTTP. Verified 193 trace entries and 66 paired rows, sequence, bounds, checksum, startup guards, storage fallback and download consistency. |
| [Browser](docs/v0111/probe_web_test.txt) and [offline viewer](docs/v0111/probe_review_test.txt) | Passed CSV round trip, simulated device and local import checks. |
| [Image information](docs/v0111/image-info.txt) and [packaging](docs/v0111/package.txt) | Valid ESP32-S31 checksum and image hash, project, version, capacity and merged image regions. |
| [Previous handler](docs/v0111/installed_handler.txt) and [browser](docs/v0111/installed_browser.txt) | The v0.11.0 software accepted the exact v0.11.1 OTA bytes in simulation. Failure paths included interrupted uploads and validation failure. |
| [Updated handler](docs/v0111/update_handler.txt) and [browser](docs/v0111/update_browser.txt) | The v0.11.1 update path passed the same simulated checks. |

## Installation and recovery

Follow [Start here](START_HERE.md). Save both files after the next [probe log](PROBE_LOG.md). Keep the stock probe connected to its original input. Stop if the screen resets, readings are implausible or the telemetry link drops. Do not update a hot or unstable controller. For a stable, cooled and idle Full installation, the prior browser image is `rollback/Cubean_VIEWE_S31_Full_v0.11.0_ota.bin`. Compare with [the original checksums](docs/v0111/base_images_sha256.txt). Use the USB instructions only for the separate USB path.

## Reproduce

Use ESP-IDF v6.1.1, the supplied sdkconfig and lockfile, and a host C++17 compiler. IDF resolves dependencies on build. The patched LVGL port ships in this package. The SDK and temporary build directories are excluded. The two web tests require Playwright for Node and CHROMIUM_PATH set to a compatible executable.

    idf.py --preview build
    python tools/make_firmware.py --build build
    python -m esptool --chip esp32s31 image-info firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin
    python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin
    python tests/run_range_suite.py
    g++ -std=c++17 -O2 tests/compare_ror.cpp main/vendor/pid_v1/PID_v1.cpp -o build/host/compare-ror
    build/host/compare-ror
    ASAN_OPTIONS=detect_leaks=0 python tests/probe_host_test.py
    node tests/probe_web_test.cjs
    node tests/probe_review_test.cjs

To repeat a sampled replay, supply original paired files to `python tests/replay_range.py probe_*.csv`. The input logs are excluded from the ZIP. The original v0.11.0 decoder is preserved in the test directory for comparison.

The OTA SHA-256 is in [firmware/SHA256SUMS.txt](firmware/SHA256SUMS.txt).
