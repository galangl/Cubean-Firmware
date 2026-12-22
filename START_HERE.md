# VIEWE S31 Full 0.11.5-bt2

Experimental display for PLCM-UES31S043H800V480C-U. Export any in-memory wizard summary before updating. Refresh the dashboard after updating.

Open Settings → Display options and tap BT to cycle through Corrected (default), PT100 calibrated and Original. The selection persists. Compare all three there. The roast graph, live BT, RoR and TP follow the selected view. Details, control, safety, saved roast data, probe files, Artisan and HiBean retain original BT. Use original BT for control targets.

Corrected rejects isolated opposing divider transients near 80 °C. During the first 180 seconds after charge it allows faster confirmed drops above 85 °C. PT100 calibrated also subtracts 5.435465 × (1 − exp(−(max(0,H−85)/50)²)) from the high curve H in °C before filtering. This estimate needs no connected reference. It can read low on another setup. It is based on bench logs and has not been validated in a physical roast. The wizard does not automatically change the fit.

## Decoder comparison

On the Roast dashboard, check for Download decoder CSV below the graph. CHARGE starts a new memory log even offline. DROP ends it. Download after DROP before another CHARGE, update or power cycle. During recording you can export a snapshot. NEW ROAST retains the last capture until CHARGE. No SD or PT100 required. The existing SD roast remains stock. A low-memory warning disables comparison only. After about 18,000 frames the log flags omissions and reserves space for events.

Use packet rows for analysis. Milestones repeat the latest available reading. Elapsed time is in ms from CHARGE. Each valid-checksum packet records raw ADC, sequence, curve used, next requested range, three temperatures, latest displayed rates (15-second window refreshed about once a second), heat, fan, selected view and transient guards. Missing readings are blank. Calibrated is a computed estimate. No independent RTD measurement is included.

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
