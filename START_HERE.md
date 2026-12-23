# VIEWE S31 Full 0.11.8-fix1

Only Corrected BT is active. The old display preference is ignored. Live BT, RoR, TP, milestones, controls, faults, SD, Wi-Fi and BLE share this measurement. The independent PT100 probe logger remains available. The optional fitted high-temperature estimate is removed. Historical roasts are not converted.

The decoder requests the high range at 80 C and low at 78 C. It rejects one isolated opposing divider transient and allows faster confirmed high-range declines during the first 180 seconds after CHARGE. A physical turning point is expected. Check the transition in both directions and compare against a reference before relying on automatic controls. ARC evidence must use cubean-corrected-v1.

Export memory logs before updating. Update an idle VIEWE Full screen using the paired OTA, then refresh the web dashboard. Repository builds are unpaired. Download decoder CSV after DROP and before another CHARGE or restart. It records raw counts, range, corrected BT and 15-second RoR, heat, fan and guard flags. The separate probe test below is optional.

## First run

1. Review PROBE_LOG.md for wiring and startup. Verify the probe assembly, insulation, routing and appliance are suitable for every temperature used. Keep electronics outside. Skip unsupported temperatures. Keep the stock sensor connected and Cubean idle with outputs off. The logger ends if Cubean leaves idle. It cannot prevent other controls from operating.
2. Insert a writable SD card before startup. Choose Standalone and open Settings → Diagnostics → Probe log. Confirm the MAX31865 settings against your module. The earlier setup used four wires, 430 ohms and 60 Hz.
3. Tap Wizard to cycle Off → Air fryer Quick → Air fryer Full. Confirm CN3 disconnected only after physically checking both CAN and RS485. Start log.
4. Set the fryer manually. Use the reference reading on the S31. Quick targets 80, 110 and 150 °C for ten minutes each. Full targets 40, 60, 70, 75, 78, 80, 82, 85, 90, 100, 110, 120, 130, 140, 150, 170, 190 and 200 °C for five minutes each, extended to seven at 75–85, 110 and 120 °C.
5. The first timer requires valid pairs and PT100 within 1.5 °C of target. The stable timer requires the existing steady_30 flag, then 120 continuous seconds with each sensor spanning at most 0.30 °C. These timers overlap. Leaving the band, a missing pair or a gap over 1.5 seconds restarts both. Instability restarts only the stable timer. Restart hold resets the current attempt. Skip target marks it skipped. A cycling fryer may never settle. Skip that point and preserve the raw data.
6. After a pass the S31 records the stable sample numbers and requests a tone subject to audio availability, mute and volume. Tap Next to advance. Stop log after the last target and wait for the SD save. This does not switch off the fryer. End heating manually.
7. Before starting another run or restarting, open Probe log on the web dashboard, let it catch up, then save the full CSV and target summary. The summary exists only in live session memory and your downloaded file. The SD card stores the original probe and range files. Keep both for analysis. A pass indicates stability only. No calibration values are applied.

Capacity is 14,400 rows, about four hours. There is no automatic resume or split. The larger buffer needs PSRAM. Check storage messages before relying on a long test.

## Build

Use the included GitHub Actions workflow or an active ESP-IDF 6.1.1 environment at 051e4c4eb20346e043cdd47bc388fde75ff8af63 with ESP32-S31 support. In a clean checkout run

    idf.py --preview build
    python tools/make_firmware.py --build build

Use only the matching _ota.bin file for an existing Full installation. Verify the checksum. The workflow builds an artifact and does not flash a device or publish a release. Prior release documents are historical. Validate on an idle bench before collecting data.

## Download earlier calibrations over Wi-Fi

On a trusted local network, open the dashboard directly and refresh it after the OTA. With the roaster idle and log stopped, open Probe log → Calibration history → Browse SD card. Filter by the boot ID or run. Choose Probe CSV, Range CSV or Both (.zip). The archive is generated during transfer, with both original filenames and contents. It does not change files on the card. Only existing, nonempty logger files can be recovered. The target summary still lives in RAM and must be exported before updating or restarting.
