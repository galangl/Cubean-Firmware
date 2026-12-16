# Cubean VIEWE S31 Full 0.9.2 • calibration release
December 12, 2026 • Full firmware for PLCM-UES31S043H800V480C-U

**Build passed. Host tests passed. No screen was flashed and no roaster was heated.** The firmware is ready for a supervised hardware evaluation. No physical fan, drum, temperature reading, thermal response, display, update, rollback or hardware timing has been verified in this release.

## Changes since Full 0.9.1

- Started with the latest project package, Full 0.9.1. Its calibration sources matched the handoff reference. Kept the temperature decoder and sensor calibration, GPIO33/34 UART, board, 0°/180° orientation, saved preset format, partition layout, dependency lock and patched display port. The original 0.9.1 binaries are in the ZIP under `rollback/`; the new firmware is in `firmware/`.
- Wait for a complete stable rolling window. Record actual command edges and BT timestamps. Keep heat separately bounded; measure 20 minutes after shutdown at the same airflow. Forced cooling is excluded.
- Fit a delayed first-order pulse response with independent full and reduced-data searches. Check elapsed coverage, withheld heating and heater-off predictions and sensitivity. Both combined and heating R² must reach 0.97. Reject inadequate responses with measured values and limits, even when the overall fit looks good.
- Display provisional settings only after model acceptance. Require a second operator confirmation before verification. Restore old settings, cool, then require a separate Save. Preserve prior verification ranges on rollback only when gains and control settings match. Freeze the elapsed clock at termination. Expand export to 4,801 timestamped rows.
- Review the budget on both screen and web. Use the updated screen or its refreshed dashboard: old companion calibration requests without the new timings cannot start a test. No companion is required. The full thresholds and schema are in ROAST_ASSIST_GUIDE.md.

## First supervised test • empty drum only

1. For the **VIEWE PLCM-UES31S043H800V480C-U** with existing Full firmware (0.8.0, 0.9.0 or 0.9.1), finish cooling, choose **Standalone** and switch all outputs off. In **Web → Update**, upload **Cubean_VIEWE_S31_Full_v0.9.2_ota.bin**. Keep power connected. After reboot confirm **0.9.2-viewe-full**, then refresh the page. The merged `_full.bin` is for USB only.
2. Check live BT against the cold machine. With heat off, check the fan and drum, then return all outputs to off. Start from idle, with a completely empty drum and plausible live BT **≤60°C**. Stay present through cooling. On the screen open **Settings → Roast Assist → Calibration** or on the refreshed dashboard open **Roast Assist → Empty-drum calibration**.
3. Review these exact settings. Do not enter gains from run 3.

| Setting | First test |
|---|---|
| Controller | Standard PID_v1 (kind 1) |
| Fan / drum | 30% fixed / on through identification, review and verification |
| Stable window / settling deadline | 60 continuous seconds, heat off / 300 s maximum |
| Heat step | 30% for at most 600 s; cut at 135°C if reached first |
| Hard BT ceiling | 140°C, including any delayed peak after shutdown |
| Heater-off measurement | 1,200 s at unchanged airflow; no beans |
| Fit / separate review | Up to 90 s / up to 300 s, heat off |
| Verification | 90°C ±2°C for 30 consecutive seconds; 30% heat cap; 420 s including approach; abort above 100°C |
| Final cooling | Heat off, fan 100%, drum and cooling on; ≤50°C within 1,200 s |
| Total limit | **4,200 s (70 min)**. Phase ceilings sum to 4,110 s; the 90 s margin does not extend heating. |

4. Choose **Review and start test → Drum empty - Start supervised test**. On the web, confirm both checkboxes and press **Start reviewed test**. The heat step starts automatically only after settling passes. A delayed temperature rise can continue after heat switches off. Keep supervising. Use **STOP + COOL** to abort; a manual heat or fan change also cancels the test.
5. If identification passes, the screen waits with heat off. During the five-minute review, open **Roast Assist → Review / results**. Check the candidate, target and limits. With BT **≤88°C** and the drum still empty, deliberately press **Drum empty - Verify now**, or check the new web confirmation and press **Start supervised verification**. If the candidate is unsupported, time runs out or verification fails, there is no verified preset to save.
6. After a passing hold the original settings return and the machine cools. Only after **Complete** and **≤50°C** can you choose **Save test settings** (web: **Save verified candidate**). This applies the candidate with heat off and keeps a rollback preset. Check that saving succeeded. The result applies only to this empty-drum hold at this airflow, not to 200°C preheat or beans.
7. Use **Web → Roast Assist → Export test data** after the run ends, before reboot or a new test. On failure, continue cooling as needed and keep the JSON and the reason under **Review / results → Next check**. Do not extend heating or relax limits to force acceptance.

## What the tests showed

**Legacy replay before modification.** The supplied Python analysis reproduced run 3 (673 samples, 597 heating, three missing timestamps). Temperature SD was 0.153°C; end-heating BT 123.205°C met the required 93°C. Only two gates failed: τ = 305 s landed on the excluded upper bound and R² = 0.96684982 fell below 0.97. RMSE = 4.89933°C passed the 5.730°C limit; delay = 36 s passed. A wider heating-only estimate is not a preset: the five-minute fit missed withheld data by 16.53°C RMSE. Version 0.9.2 correctly rejected the old trace as insufficient: its 16 zero-heat samples span just 15 seconds from shutdown (minimum 1,197 s and 960 rows). No candidate or gains were taken from run 3.

**Synthetic plants, not recommended gains.** The simulator supplies a known command delay, temperature response and sensor noise. The slower cases include skipped acquisition intervals; the 1,000 s tests also include initial drift. The simulator explicitly confirms the hold as a test operator would.

| True τ / delay | Fitted τ / delay | True → fitted K (°C/%) | Withheld RMSE heat / off | Result |
|---|---|---|---|---|
| 95 / 10 s | 94.59 / 10 s | 8 → 7.993 | 0.062 / 0.057°C | All three controllers passed |
| 1,000 / 18 s | 999.15 / 18 s | 7.4 → 7.376 | 0.115 / 0.124°C | All three controllers passed |
| 1,018 / 36 s | 1,014.60 / 36 s | 7.6 → 7.587 | 0.097 / 0.120°C | Standard PID_v1 passed |

An asymmetric plant had combined R² = 0.98025 but failed heating R² (0.95082) and withheld heating RMSE (12.292°C vs 5.876°C maximum). A 1,600 s plant lacked time coverage (1,781.86 vs 2,393.82 s required). A 72 s delay reached the excluded 60 s boundary. Flat data and inadequate target range failed. A separate 250 s plant passed identification but missed the 420 s hold deadline: heat stopped, prior settings returned, saving remained blocked. A successful identification does not guarantee a successful hold.

**Host checks** — logs, the replay findings, simulated screenshots and build evidence are in `docs/v092/` in the ZIP.

| Check | Result |
|---|---|
| State machine | 98/98 interruption and limit cases: 14 conditions in all seven active phases, including STOP, manual controls, telemetry loss, faults, panel, maintenance, ceiling and total timeout. Tested cancellation, heater off, cooling, restoration, frozen elapsed time and restart. |
| Thermal boundaries | Drift followed by stability, persistent drift, gaps, pulse cutoff, delayed post-shutdown peak above ceiling, altered airflow, phase deadlines, verification feasibility, overshoot, broken and continuous dwell, cooldown, Save and rollback passed. |
| Persistence | Simulated NVS using the shipping settings function: interruption during a live hold did not write provisional gains. Reboot kept heat off. Verified Save, rollback, tested conditions and the staged profile survived simulated restarts. |
| Protocol and browser | Invalid timing and stale or duplicate commands blocked; no candidate from a rejected estimate. Full pagination of 4,801 rows in 27 pages passed in C++ and in a Chromium JSON download. Verified explicit second confirmation, disabled Save, shared STOP, four themes and mobile layout. |
| Touch display | 88/88 LVGL runs: 11 pages × four themes × two orientations, including keypad limits (4,109 rejected and 4,110 accepted for a 600 s step), verification/rejection and cancellation. Display handoff check passed. |
| Regression | Core decoder, framing, temperature faults and recovery, shared control, profile actions, preheat and CHARGE handoff passed. Host controller tests used address and undefined-behavior sanitizers. |
| OTA | Production upload handler and Chromium update flow passed with the compiled bytes. Simulated flash failures, invalid/truncated input, STOP and interrupted transfers retained the old boot selection. Success required matching version and image hash on reconnect. |

## Firmware verification

Built using the pinned ESP-IDF 6.1.1 source at `f055aa2808c74600d73215977dc53365f2b4010d` (image SDK string `f055aa28`), preview target `esp32s31`. Ran `idf.py --preview build`, then `python tools/make_firmware.py --build build`. esptool 5.7.0 confirmed **chip 32 (ESP32-S31)**, project **cubean_viewe_full**, version **0.9.2-viewe-full**, valid checksum and image validation hash. OTA rollback is enabled. The app is **3,160,736 bytes** in a 6,291,456-byte slot, leaving 3,130,720 bytes. The standalone OTA payload matches the build output and the application region at 0x20000 in the merged image.

OTA file SHA-256: `7c27406e3327efd3ec5bcf35446b5ce82db27dfc723ca57869a4669514f56eaa`

**Hardware still required:** confirm the installed version and live BT, actual fan and drum, timing and control response. The host tests simulate the plant, display, storage, and network/flash interfaces. They cannot establish how closely this physical roaster follows a first-order model. A rejected fit is a valid result. Do not increase heat or raise thresholds based on these simulations.
