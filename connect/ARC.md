# Cubean Adaptive Roast Control

VIEWE S31 Full 0.10.0 · Cubean Connect for Windows 0.4.2 · December 14, 2026

**Start with Observer.** It runs alongside an ordinary manual roast or a standard profile. It cannot change the outputs. The predictive heat and hybrid options are experimental and require an explicit supervised start after CHARGE through the S31 web dashboard or the [Cubean Roast Control plugin](CHATGPT_ARC.md). The screen runs the control loop locally. Losing the browser, Connect or ChatGPT will not stop it.

## First run

1. Confirm the screen is a **VIEWE PLCM-UES31S043H800V480C-U**, ESP32-S31, already running VIEWE Full with the existing dual OTA layout. Finish cooling, select Standalone and turn all outputs off. Keep power connected throughout **Update → application firmware**. Choose only **Cubean_VIEWE_S31_Full_v0.10.0_ota.bin**. After restart, confirm **0.10.0-viewe-full** and refresh the browser. The merged full image is for USB recovery or first installation. See the firmware START_HERE.md for details.
2. Check cold BT against a reference, confirm valid RX packets increase and check that all outputs remain off. Check the orientation and STOP control. Do not start heating if readings are missing or implausible. Keep the operator present and the physical controls accessible.
3. Exit your previous Connect instance from the Windows tray. Extract the complete 0.4.2 ZIP to a new folder. Run **CubeanConnect.exe**, then **Connect**. Use the existing screen and credentials. Your history remains in the per-user database. The launcher uses Python 3.11+ with Tk. Retain the old folder for rollback.
4. To try a saved file without heating, open **Learning review → Import roast**, choose the app export or a Cubean SD history JSON and confirm the import. Use **Review roast → Replay 30 s forecasts**. The plot compares predictions made 30 seconds earlier with recorded BT. The heat and fan values in the recording are commands. No command is sent during replay.
5. For the first live recording, save the bean name and exact green weight on the screen or in **Roast Assist → Save batch details using profile weight**. Keep Connect running from before CHARGE through DROP. Use your usual supervised manual workflow. CHARGE ends preheat and retains current heat. Leave **Start profile** and **Start ARC profile** alone. The live forecast appears on the web dashboard, on the touchscreen under **Settings → Roast Assist**, and in **Learning review**.
6. Mark real milestones, unload and mark DROP as usual. After the recorder receives the completed graph, refresh Learning review and choose **Review roast**. Look at the ARC forecast check, missing-data warnings, actual settings, color if available and cup notes. Repeat only when you want another roast with matching conditions. There is no automatic excitation test with beans.

## What you see

| Display | Interpretation |
| --- | --- |
| Observer | ARC does not adjust outputs. An explicitly started standard profile still follows its own schedule and PID or ADRC. |
| BT trend | A line fitted to the last 15 seconds of measured BT. The S31 waits at least 90 seconds after CHARGE, requires enough recent samples and suppresses steep declines. |
| Model forecast | Forecasts use past commands, fitted delays and the assumption that current heat and fan settings continue. Out-of-range conditions revert to the trend. A dash means there is insufficient support. |
| Gap vs target | Forecast BT minus the staged target 30 seconds ahead. A positive value means the forecast is above target. |
| Predictive profile trim | ARC evaluated bounded alternatives. The displayed offsets are percentage points relative to the standard control request before the final heat cap and slew limiter. |
| Standard profile active | Outside the learned range or while waiting for sufficient history, the ordinary profile is still in charge. |
| Color | RoastSense remains optional. Measured Agtron and crack signals are available for review alongside BT. Missing color creates gaps. Color has no actuator authority. |

A stock probe cannot independently measure chamber, drum-wall or bean-surface temperature. ARC predicts the existing Atom S3 Lite BT signal. A smaller forecast or tracking error does not establish better flavor.

## When Connect offers a model

Connect stores each observed run and evaluates it after DROP. Imported files are useful for replay but lack a live audit of control state. They cannot qualify for model export or automatic schedule learning. An old observed run can be rechecked with the replay button.

- Use at least two different complete recordings from the same controller, firmware and decoder with the same bean name and weight, and charge BT within 5°C of the evaluation roast. Keep machine configuration, roast preparation and coffee comparable. The software cannot detect every physical change.
- Each run needs at least 300 valid samples, at least 98% BT coverage, gaps no longer than two seconds, and a sufficiently continuous control record. Faults, known stale telemetry, paused profiles and interrupted sessions disqualify it. Manual roasts can provide response data.
- The fit uses up to seven earlier matching runs. It estimates loss, heater gain and delay, and where supported, an independent fan gain and delay. It searches every two seconds from 0 through 26 seconds and rejects boundary results. With fixed airflow it can fit a heater model only. When the controls move together or the fit is ambiguous it can decline both. Do not deliberately force changes to obtain a model.
- The most recent run is kept separate from coefficient fitting. Its own fit must agree on delay within 4 seconds and on loss and gains within 45%. The test requires at least 15 forecasts spaced five seconds apart and at least 40% coverage of the eligible window. The test RMSE must be at most 2°C, at least 10% better than the trend, with at most 5°C peak error at the spaced test points. These overlapping windows are not independent experiments.
- These are engineering screening criteria. A model that passes has evidence of predictive value on a separate batch. The test cannot prove cause, closed-loop stability or accuracy in later roasts. The 15 and 60 second forecasts and predicted RoR do not have separate pass criteria.

## Optional supervised profile control

1. In **Learning review → Review roast**, examine the evidence and download the ARC model if offered. Only use a file from your own trusted Connect installation. The model ID is a reference, not a cryptographic signature. Keep the file separate from roast history and profile files.
2. While idle in Standalone, save the same bean name and weight. Stage a reviewed profile with matching weight, planned heat and airflow, a nonzero trim, and appropriate temperature, power and time limits. Check the selected controller and its 1,000 ms period. Do not increase existing limits to force acceptance.
3. Open **Roast Assist → Model and supervised start** on the screen's web dashboard. Select the JSON, verify the controller, scope and held-batch error, then choose **Load model only**. Loading does not change outputs. You can unload it. The model is held in RAM only and clears on STOP, DROP, profile end and restart.
4. If proceeding, use your normal supervised preheat and CHARGE. Check the measured charge and reviewed plan. For a first model trial, observe the predictions during a manual roast. For a later supervised predictive run choose **Predictive heat**, confirm the shown profile and model, then explicitly press **Start ARC profile after CHARGE**. The ordinary **Start profile** button always starts standard control. Manual heat, fan or drum adjustments pause profile actuation. **Resume** uses standard control and does not re-enable ARC.
5. ARC evaluates a 30-second horizon each controller period. Its heat adjustment is limited to ±3 percentage points, inside the existing trim, heater ceiling and slew limits. The hybrid option requires supported fan evidence. It can add up to two fan points only from marked Dry end until FC start. The reviewed fan schedule is the lower bound. The drum follows normal profile behavior. ARC does not raise controller limits, tune gains or change the target curve.
6. Monitor actual BT, exhaust, drum and heater throughout. For a problem use the local STOP + COOL control or the machine's appropriate emergency procedure. STOP and DROP are separate actions. You still unload the coffee physically. Confirm heat has stopped and supervise cooling.

The between-roast schedule proposal remains separate. It requires comparable, uninterrupted automatic profile runs. It moves part of repeatable feedback into a draft. With a supported ARC fit it can also consider consistent error after the learned heat delay plus ten seconds. Each change remains within three heat points. Review the parent and proposed profile before staging. ARC and standard runs are separated for this comparison.

## Recovery and checks

If a model is unavailable, review the displayed reason. Standard profiles and manual operation work independently. If a connection is lost, rely on the local operator and screen. Restart Connect when idle. Missing control history can exclude a roast even if BT samples are recovered.

For a firmware rollback, allow cooling to finish, disable all outputs and select Standalone. Upload the previous **0.9.7 OTA** from the firmware ZIP's rollback directory through Update. Verify the installed version and refresh the browser. Use the retained previous Connect folder to roll back the desktop app and refresh the plugin connection. Back up the complete roasts folder while Connect is stopped before changing the installation.

The real screen, roaster, radio, optics, thermal behavior and Windows native installation were not exercised during development. See the validation notes for software tests and their limits.
