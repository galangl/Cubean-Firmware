# Cubean Roast Assist — first use

VIEWE S31 Full firmware **0.10.0** · Windows companion **0.4.2** · December 14, 2026

For the new live forecast, learning criteria, limits and optional supervised start, read [Adaptive Roast Control](ARC.md).

## Import a previous roast

For a Cubean app export or downloaded SD log, select **Learning review → Import roast → Choose JSON file**. To read the screen’s SD history directly, select **From Cubean**. Check the preview and select **Add to Learning Review**. A local import does not require a screen firmware change. It preserves roast data for review, not automatic PID verification. See README.md for supported logs and limits.

## Install the matching releases

The screen image is for **VIEWE PLCM-UES31S043H800V480C-U (ESP32-S31, 800 × 480)** with roaster TX GPIO33 / RX GPIO34. It is not a Waveshare or ESP32-S3 image.

If your screen already runs **0.8.0-viewe-full**, **0.9.0-viewe-full**, **0.9.1-viewe-full** through **0.9.7-viewe-full**, finish cooling, select Standalone and turn all outputs off. Open its web **Update** page and upload **Cubean_VIEWE_S31_Full_v0.10.0_ota.bin**. Keep power connected and wait for the installed version/hash confirmation. Then reload the dashboard (Ctrl+F5 if needed). Normal OTA preserves Wi-Fi and saved settings. The full USB image is for a first installation, recovery, or migration from Touch/MCP 0.7.x; follow the screen firmware package’s START_HERE.md. Never upload the `_full.bin` through the browser.

Extract **Cubean Connect Windows 0.4.2** to a permanent folder. Exit the previous connection app/terminal instances, open **CubeanConnect.exe**, and click **Connect**. Existing per-user settings and the remembered Windows credential are reused. Keep the original folder as a fallback. The app uses your existing Python 3.11+ installation; first-time dependency setup still needs internet. Use your existing ChatGPT tunnel/plugin; after restarting the companion, refresh the custom MCP server's tool list if the new tools do not appear. No new key is required merely for this upgrade.

Windows **Learning review** opens `http://127.0.0.1:8880/review`. **Open roast dashboard** opens the screen. On a Pi, use `http://cubean-pi.local:8880/review` or the Pi's IP. Run one companion for your existing tunnel. Changing connection software never starts a roast.

## 1. Empty-drum calibration

Use the updated screen or its refreshed web page for this workflow. Older clients that omit the new phase budgets are rejected. No companion, tunnel or ChatGPT connection is needed for calibration.

### First supervised test • empty drum only

1. For the **VIEWE PLCM-UES31S043H800V480C-U** with existing Full firmware (0.8.0, 0.9.0, 0.9.1 through 0.9.7), finish cooling, choose **Standalone** and switch all outputs off. In **Web → Update**, upload **Cubean_VIEWE_S31_Full_v0.10.0_ota.bin**. Keep power connected. After reboot confirm **0.10.0-viewe-full**, then refresh the page. The merged `_full.bin` is for USB only.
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



### Evidence and rejection rules

This identifies the thermal response to a command. It does not change the temperature decoder or calibrate the probe. All timings below are seconds unless marked otherwise.

- The test uses actual sensor acquisition times in milliseconds, at most one new reading per elapsed one-second bucket. The baseline needs a full contiguous window of 30–120 s, ≥25 samples, SD ≤1°C, absolute end-to-start difference ≤2°C and absolute linear trend ≤1°C per window. A missed bucket resets the window, never the 300 s deadline. Heat starts only at a stable BT ≤60°C.
- Editable limits: whole-number heat 5–40%, fan 10–100%, step 180–600 s, ceiling 100–220°C, target 80°C to ceiling minus 15°C, band 1–3°C, dwell 15–90 s. The total limit is 3,510 s plus the configured step or higher, up to 4,800 s. The heater always cuts 5°C below the ceiling or when the heat timer expires. Reaching the hard ceiling at any time aborts. Any loss of fresh BT (over 3 s), fault, panel activity, maintenance or unexpected airflow also aborts.
- Model input is one measured rectangular command at the reviewed amplitude with separate on/off timestamps, plus the mean baseline. The delayed first-order response is the difference of the two delayed step responses. For time t relative to heater start, pulse width W, delay L, gain K, time constant τ and step H, prediction is baseline + K H [g(t−L) − g(t−W−L)], where g(x) is zero for x ≤0 and 1−exp(−x/τ) otherwise. Never substitute the planned baseline duration for heater start. Never interpolate missing samples. Review, PID verification and forced cooling are excluded. A fixed-airflow violation invalidates the test.
- Require ordered input, heating ≥150 s and ≥150 samples, ≥80% sampling in each phase, maximum sample gap 4 s, and a measured off span ≥1,197 s (1,200 s minus telemetry tolerance). End-of-heating rise ≥15°C and BT ≥target +3°C. Elapsed time from heat start to final response sample minus delay must cover ≥1.5τ; the off span minus delay must cover ≥0.5τ.
- Independently search the full data and a subset excluding the last 20% of the heating interval and last 30% of the off interval by elapsed time. Use least-squares gain for each delay and τ, with independent grid refinement. Both fits need 0 < K < 30°C per heat percentage point, 15 < τ < 2,400 s and 0 < delay < 60 s. Search endpoints are not accepted. Overall and heating-only R² must each be ≥0.97. RMSE must not exceed max(1.5°C, 6% of measured rise) on the full, heating-only, off-only and both withheld segments. Changes from full to reduced-data estimates must be ≤20% in τ, ≤15% in K and ≤8 s in delay.
- A passing model can propose provisional settings only. The PI calculation uses a delay-aware response time max(30, min(90, τ/2), 3L); the integral time accounts for the different controller startup behaviors. LADRC starts from b0 = K/τ. The slew is capped at the previous setting or 5 percentage points/s, whichever is lower. Verification is blocked if even an optimistic approach at maximum reviewed heat plus the hold cannot fit the original 420 s limit. It still has to pass the real hold in time. This test does not adapt gains in the background.
- Review the measured failures and thresholds. An estimate in `model` is diagnostic. The details include `identification`, `failedChecks`, and a distinct `candidate` only when eligible. A candidate is provisional until the hold passes and cooling completes. No partial result resumes after reboot. Cancel, STOP or failed verification restores old gains and switches off heat. Eight occupied preset slots block a new calibration save; no existing slot is overwritten.
- The export now includes the start/stop command times, failed checks, post-shutdown peak, validation statistics, and sample rows [seconds from start, BT °C, heat %, fan %, state code, drum]. The first column retains millisecond precision. States: 1 settling, 2 heating, 10 heater off, 3 analysis, 4 review, 5 verification, 6 final cooling. Terminal states 7 complete, 8 failed and 9 cancelled have frozen elapsed time. The 4,801-row capacity covers the full 80-minute ceiling. Export only after the test has ended.

## 2. Observe a manual roast with beans

Enter batch name/notes and weight. Keep the weight, bean context, fan plan and preheat conditions consistent for comparisons; your 150 g batches should be compared with matching batches.

Roast manually as usual with Cubean Connect running. You load/unload beans and mark the real milestones. The companion records temperatures, reported output commands, settings, events and interruptions locally without ChatGPT polling. It may identify a provisional loaded thermal response if heat and fan changes provide enough information. A normal roast may be insufficient; the software must say so. It cannot validate gains that were inactive during that roast.

Use **Learning review** to view/export evidence and add tasting notes. In ChatGPT, ask: “Review my last roast and suggest adjustments without changing controls.” There is no automatic relay/oscillation test with beans in this release.

## 3. Follow a reviewed profile

Three starting points are available:

| Source | How to prepare it |
| --- | --- |
| Saved roast | History → Use profile on the screen's web app, or Learning review → Review roast → Create saved-roast draft; import that JSON in Roast Assist. Requires recorded BT plus actual heat/fan commands. |
| Custom curve | Enter 2–64 rows of `seconds, target BT °C, base heat %, fan %`, starting at second 0. Review the plot and all limits. A temperature curve alone is not a heat/fan plan. |
| AI draft | In ChatGPT ask for a draft using batch details, saved roasts and available model evidence. ChatGPT can assess/stage a reviewed profile through MCP. Selecting AI draft in the dashboard does not itself call an AI service. |

Set the batch weight to match, select a suitable preset, and stage the profile while idle. Staging saves the profile but does not heat. PREHEAT remains a separate operation. **CHARGE turns preheat off and keeps current heat in manual mode.** After physically loading and marking CHARGE, choose **Start profile** explicitly.

The screen executes the accepted profile locally. It first uses the base heat schedule through the chosen charge/turning-point interval, then applies bounded PID/ADRC temperature correction. It controls the reviewed fan schedule and keeps the drum on. A browser, laptop, Pi or ChatGPT disconnect does not interrupt that local control loop.

A manual heat/fan/drum change pauses profile actuation immediately; the timer and logging continue. **Resume at current time** is separate, with fresh BT and limits checked again. STOP, a fault or the endpoint ends the run; Resume cannot reheat it. At the endpoint/time/temperature limit, heat stops and cooling starts. **You still physically unload the beans and mark DROP.**

For a supervised predictive run, review [ARC through ChatGPT](CHATGPT_ARC.md). Standard Start and Resume keep ARC in Observer.

## Learning between roasts

The companion checks each completed roast for gaps, faults, manual changes, matching conditions and active profile coverage. It keeps raw completed evidence separate from later setup changes. Restarted sessions are never spliced together.

Two comparable, complete runs of the exact profile are needed before the first bounded heater-schedule proposal. It transfers part of repeatable feedback correction into a future base schedule, with an optional delay-aware term described in ARC.md. The combined change stays within three percentage points at each point. Target curve, fan plan, PID/ADRC settings and heat ceiling stay fixed. A proposal never applies or starts itself.

Review the before/after schedule, source roasts and limitations. Download the candidate and import/stage it while idle, or ask ChatGPT to stage the reviewed candidate. The parent profile remains downloadable for rollback. A worse comparison blocks further automatic revision; repeated comparable results are required before labeling an observed improvement. These are initial review heuristics, not a guarantee of improved roasting or flavor.

Loaded PID/ADRC candidates are separate proposals derived only from supported loaded models. Ask ChatGPT to prepare one, review it, save it as a new preset while idle, then validate with a supervised matching batch. Gains are not rewritten during a roast. Imported presets do not acquire an on-device verified badge.

A new custom background curve can be assessed against matching measured response coverage. Unsupported conditions are marked unvalidated. Cup notes guide profile choice separately from tracking scores. Better curve tracking does not automatically mean better coffee.

## What is saved and what continues

| Item | Location / behavior |
| --- | --- |
| Wi-Fi, staged profile, active/previous PID settings and up to 8 preset slots | Screen NVS. Survives ordinary restart/OTA. Heat and automatic operation always start off. |
| Current graph and unsaved calibration trace | Screen RAM. Lost on reboot. Existing SD roast logging remains available when mounted. |
| Roast/calibration evidence, model estimates, learning candidates, taste notes | Windows `%LOCALAPPDATA%\CubeanConnect\roasts`, or Pi `/var/lib/cubean-connect/roasts`. SQLite database; preserved across application upgrades. |
| Companion disconnected | Screen continues local controls. Reconnection backfills available screen graph data; it cannot recover unavailable samples or prove unobserved control state. Incomplete evidence is excluded from automatic learning. |
| Backup | Export individual evidence from Learning review. For a complete backup, exit Cubean Connect or stop the Pi MCP service and copy the entire `roasts` folder, including any SQLite sidecar files. |

The Pi review page is reachable by devices on its trusted LAN; it has history/review/taste actions and no actuator endpoint. The screen dashboard continues to allow control from its trusted network. Do not forward either port to the public internet.

## ChatGPT examples

- “Read Cubean status and Roast Assist details without changing anything.”
- “Review this empty-drum calibration plan and explain its limits.”
- “Assess this proposed background curve against my matching roast data.”
- “Make a draft from my last successful roast; do not start it.”
- “Compare the latest learning candidate with its parent and explain the changes.”
- “Show the PID/ADRC proposal and previous settings before applying it.”

Continuous control and automatic test timing run on the screen. The companion records/analyzes locally. ChatGPT supplies requested review and explicit actions; it is not an unattended real-time supervisor.

## Validation status

This is a development release. The actual S31 firmware compiled and its full/OTA images were checked. Core state machines, simulated thermal responses, OTA handler shims and desktop browser/LVGL interfaces passed software tests. Use the S31 or its own web interface for empty-drum calibration. The older MCP calibration form omits the current timing and verification fields. The package includes exact test results and reproducible source.

No real roaster was heated, flashed or automatically tuned during this work. Physical display/audio, temperature accuracy, actual thermal response, Wi-Fi/flash reboot/rollback, native Windows setup and Pi installation still need verification on your hardware. The previous DROP/COOL-off restart was not reproduced on hardware and is not claimed fixed.
