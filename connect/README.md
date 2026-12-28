# Cubean Connect 0.4.19 • Windows OBS relay

Exit the prior app. Extract the whole ZIP. Check the screen address in Connect and click OBS once each time Connect starts. Copy the local URL into OBS on the same PC. Use 400 × 240 and shutdown when hidden. Remove all direct S31 /cast sources, including previews on phones. The local relay shares one upstream request stream, keeps the last complete frame on errors and labels stale video after four seconds. It requests frames only while viewers poll. Exit Connect to shut it down. Use the physical S31 for supervision. All local apps can access the local view while enabled. Hide private screens before streaming. No OTA needed for 0.11.21.

The 0.11.21 OBS image reads the pairing from the verified previous paired sTune7, sTune8 or sTune9 partition at each boot. Install once by app OTA from the working paired release. Do not erase, flash via full USB, or install twice. Keep your private paired OTA for recovery. Confirm CHARGE AUTO with an empty, cold machine and verify your saved settings before operation. If the old image is missing or invalid, automatic chute communication stays off. Reinstall the private paired OTA to recover.

# Cubean Connect 0.4.17 • Supervised Windows test build

Exit the old app and extract into a new folder. Start CubeanConnect.exe. No firmware is installed. Select Supervise after connecting. Start with read-only analysis and replay. The current session panel shows S31 mode, profile state, evaluation status and advisory forecasts. Use Backtest for recent completed local records. Historical reports do not authorize control.

For Phase 4, use the existing S31 or Connect tools to stage a compatible profile and load a trusted compatible ARC model before the roast. Thermal replay coefficients are experimental and cannot be loaded as an ARC model. The desktop will not silently stage, charge, start or fall back. If no suitable model exists, keep collecting supervised records.

After actual CHARGE use Review heat or Review hybrid. Check controller, batch, limits, loaded model, profile points and mode. Hybrid needs separate fan evidence. If you are at the machine and intend to run that exact profile, select Start reviewed profile and confirm locally within 30 seconds. A fresh status and the original S31 bridge checks must pass. The S31 runs the bounded control loop. Connect sends one start attempt. On an uncertain result check the S31 immediately. Never assume the machine stopped.

Stay beside the machine. Use local controls for DROP and STOP / COOL. Closing the app, losing the link or pausing a profile can leave heat on. Manual changes can disarm ARC. Forecasts never issue commands. No remote unattended scheduling.

# Cubean Connect 0.4.15 • Phase 3 Windows test

Exit the old app, extract into a fresh folder and launch CubeanConnect.exe. Open Forecast in the header. During a supervised roast the panel shows 15/30/45/60 second BT and RoR projections from the displayed graph time. Requires 120 s elapsed and 41 valid consecutive readings. The panel expires after 12 seconds without a poll. Older firmware graphs, faults and gaps may suppress output.

Refresh MCP tools and call get_live_forecast or get_roast_status. Use backtest_forecasts(limit=3) to score recent completed roasts locally against recorded BT and RoR. Scores are mean absolute errors on overlapping windows, not confidence bounds. ThermalReplay.pyw also scores the selected CSV with a recorded ror_c_per_min column.

The forecast uses the latest recorded RoR and its trailing slope, clamped to ±0.2 °C/min per second and damped exponentially over 35 seconds. BT integrates that trend. Independent of Phase 2 calibration, firmware ARC, and PID. Sudden control changes and crack events can invalidate it. Read-only and experimental.

# Connect 0.4.14 • Offline thermal replay

Exit the old app, extract into a fresh folder and launch CubeanConnect.exe. Refresh MCP tools. Ask for thermal_replay with no arguments to test your latest complete saved roast. Earlier matching controller, firmware, decoder, bean and weight runs train a ridge model. Otherwise it holds out the last 30% of usable windows with a separation gap. Ten-second predictions use recorded BT, prior rise and lagged settings from 120 s onward. Windows overlap. Compare mae_c against constant_slope_mae_c. Coefficients are associations, not isolated physical effects. No live control, PID updates or saved model writes.

For exports, double-click ThermalReplay.pyw using Python 3.11+ with Tk. Select a Cubean empty-drum JSON, a complete roast CSV with DROP, then optional older matching CSVs or Cancel. No uploads. A failed trace can supply only an exploratory step timing proxy. The fallback is 10 seconds.

# Cubean Connect for Windows v0.4.13 (Phase 1 test)

Exit the previous app and extract to a new folder. Open CubeanConnect.exe with your existing Python installation. Refresh the MCP tool list after connecting. Try analyze_roast(samples=60) or use list_roast_history and pass a saved roast_id to analyze_roast for the whole record. get_recent_roast_data also includes window_analysis. No new desktop panel or automatic adjustments. Null RoR windows mean insufficient continuous data. Incomplete saved runs cover recorded samples only.

## Earlier release notes

## Empty-drum calibration

Connect 0.4.9 recognizes **0.11.17-stune6-viewe-full** and retains sTune5, FC10, FC9 and PRE1 support. It adds no commands and installs no firmware.

Start sTune on the S31 or its dashboard. The legacy Connect start tool does not support sTune. **Review required** means the provisional candidate is waiting for a decision. The desktop requests one system bell per review and shows seconds left at the latest poll. Polls are usually about eight seconds apart. Review promptly. Cooling can change the forecast before the timer runs out. Follow the live countdown on the S31 under **Roast Assist → Review / results**. Verification will heat only after separate confirmation. If you decide to proceed, supervise the empty drum and use **Drum empty - Verify now** when enabled. Saving is separate after successful verification and cooldown.

The read-only `calibration_check` includes `phase_remaining_s`, `candidate_ready` and `can_verify` when available. During review, `review_required` flags a pending decision. The screen can keep verification disabled until its checks pass. Confirm timing on the S31. A reported `review_expired` means verification never started and nothing was saved. Check all failure details, including any starting temperature constraint. Connect never confirms or extends review.

When the S31 reports a test, the desktop shows its phase. A failed heater-off check shows the prediction error and the allowed limit. In the S31 web dashboard, use **Empty-drum calibration → Export test data** before starting another test or rebooting. A failed test cannot provide a verified preset.

In ChatGPT, ask Cubean Roast Control to read the calibration result. `get_roast_status` includes `calibration_check` for the latest reported run. The planned heat step and commanded pulse are distinct from the live heater setting. None measures actual electrical output. The signed baseline trend uses °C/min. A negative number means the probe was cooling during the baseline. If the test stopped before a pulse because the baseline was moving, export the data first. Let the empty drum stabilize before reviewing another supervised test. The signed heater-off bias is predicted temperature minus measured temperature in °C. On FC10, the status may show only a failure from the device notice. `get_thermal_dynamics` retrieves the detailed calibration plan and fit when available. Unknown values stay absent. A large heater-off prediction error alone cannot identify its physical cause.

If you have the Windows ZIP, exit Connect from the tray while idle. Extract the whole ZIP into a new folder and open CubeanConnect.exe. Check that the title shows 0.4.9. The GitHub source directory omits the executable, icon and tunnel binaries. To test from source, overlay this directory on a separate copy of the 0.4.8 distribution. The old checksum files describe only the original distribution.

## First crack on VIEWE S31 Full

During a roast, the desktop shows the latest detector status and a short explanation when pops are present. **Possible first crack** means the S31 has an advisory prompt. Listen and decide on the S31 or its dashboard. Mark FC START when you hear onset. Use False Alarm for a mistaken alert or Dismiss to discard the prompt without treating it as a false-alarm label. The desktop refreshes about every eight seconds, so it can lag or miss a short event.

Ask Cubean Roast Control, “What first-crack evidence is the screen seeing?” The existing `get_roast_status` response includes `first_crack`. Only `events_seconds.FC_START` records the mark. A value of −1 means unmarked.

- A candidate can include `first_pop_ms`, `alert_ms`, `pop_count` and `paths_agree`. Times are milliseconds after charge. The audio evidence is frozen while the prompt is pending. The meter percentage describes evidence strength and cannot be read as a probability.
- When available, `first_crack.context` includes current BT, RoR and its 15-second change, time after dry end, heat and fan settings, drum command (0 or 2), filter setting, and time since a drive change. These readings can change while the prompt is open. The context also reports mic level, pops, the required count and a brief interpretation.
- `typical_minus_bt_c` is the historical reference temperature minus current BT. A positive gap means the beans are below that reference. The reference depends on earlier manual marks. It cannot confirm that a pop was first crack.
- `pressure_pa` is signed differential pressure from the paired chute sensor. It does not establish airflow. `agtron`, `optical_rate` and `optical_crack_signal` come from a live RoastSense meter. Its crack signal is an instrument reading, distinct from the microphone pop count.
- Missing sensors and unsupported fields are omitted. Older releases may return only status, a meter and candidate details. If the firmware supplies no detector data, the bridge reports `not_reported`. There is no cached advisory fallback across reads.

## Predictive preheat on S31 PRE1

With Cubean PID selected, open Preheat on the touchscreen and tap the mode button until it reads Predictive. This experimental mode must be selected locally. Connect does not start it. CHARGE retains the current heat and switches to manual. The S3 chute can move on CHARGE.

Connect reports the current stage, filtered rise in °C/min and the estimated additional rise in °C. The estimate is a controller forecast. The observed peak is measured separately and may miss changes between samples. The controller's coast stage can still apply heat. The observed_coast metric requires a zero heater command.

In preheat.json, predictive_rows aligns one-to-one with rows for Predictive runs. Changing mode starts a new trace. Copy the file before another run. Previous firmware still supports basic observations.

## Thermal observations

1. Refresh your ChatGPT connection if get_thermal_dynamics is missing.
2. Keep Connect open before and during an ordinary supervised preheat. Ask Cubean Roast Control to read thermal dynamics. get_roast_status includes recent trends even if the tool list has not refreshed. get_thermal_dynamics adds up to 901 observations and available calibration diagnostics. No new control commands or automatic gain changes.
3. For an offline comparison, open Preheat_Lab.html from the Windows package and load %LOCALAPPDATA%\CubeanConnect\preheat.json in its file picker. The desktop replaces that local file on each successful preheat observation. Copy it before the next preheat to retain a run. Check the file timestamp if the folder was unavailable or Connect disconnected. No credentials are stored there.
4. Compare the dots with the three simulated curves. Time zero is the first retained reading. Only the first 15 minutes are plotted. Match the starting temperature and use the closest available gain, lag and time constant only if you have a verified model at comparable conditions. The simulator target is fixed at 200°C. It cannot send commands.

Desktop readings are usually about eight seconds apart. This can miss short delays, changes and peaks. A 30 or 60 second slope needs four readings spanning at least 65% of the window. Coast is measured from the first observed zero heat after a positive setting with unchanged fan and drum until another command change. A peak at the latest sample may still rise. MCP history resets on phase, session, target, calibration run or connection changes, invalid readings and gaps over 25 seconds. A verified empty-drum model does not establish loaded behavior. Heating and cooling are different experiments.

To update, **Exit** the previous Connect from the Windows system tray, extract this entire ZIP into a new folder, open **CubeanConnect.exe** there and confirm **0.4.9** in the title. Click **Connect** using the existing screen address and saved connection settings. Refresh the desktop shortcut through **Add desktop shortcut**. Existing history, tunnel settings and stored credentials continue to use the same per-user locations.

## Adaptive Roast Control

Read [ARC.md](ARC.md) before the first test. Exit the previous tray instance, extract this ZIP into a new folder and launch CubeanConnect.exe. Connect to the same VIEWE. **Learning review → Review roast → Replay 30 s forecasts** works with existing history. Live ARC control needs VIEWE Full 0.10.0 and a separately reviewed model and profile. Observer is the default.

**[Using ARC through ChatGPT](CHATGPT_ARC.md)** covers the one-time plugin refresh, an output-free check, examples and manual overrides. Use `get_roast_guidance` for a snapshot of current and forecast errors. `get_arc_evidence` checks a saved recording. `load_arc_model` and `unload_arc_model` manage the S31's temporary model. `review_arc_profile` checks the actual staged plan and mode. Only a separate, explicitly requested `start_arc_profile` begins supervised predictive operation. The existing S31 dashboard workflow remains available.

## Roast Files (VIEWE Full 0.10.0)

Open **Learning review → Roast Files** for the file manager. Choose a JSON file and either **Upload to screen** or **Prepare for ChatGPT**. No history import is needed. See [ROAST_FILES.md](ROAST_FILES.md) for the Wi-Fi tab, MCP tools and manual vs automatic following.

## COFFLOL RoastSense Pro

[Install and test the meter](ROASTSENSE.md) using VIEWE Full 0.10.0. Pair on the screen under **Connect → RoastSense**. Open **Learning review** to see the readings and saved Agtron curves. The desktop does not need a second Bluetooth connection.

## Bring a saved roast into Learning Review

**Cubean app JSON:** In **Learning review → Import roast → Choose JSON file**, open the original export. Check the preview and click **Add to Learning Review**. Use **From Cubean** only for the screen's SD card. No screen firmware change is needed for a local file.

Tested with Cubean app export 1.0.2 (`roaster.skywalker.cubean`, °C, one-second samples, weights in grams). The importer follows the marked Charge and Drop, skips warm-up and cooling samples, and uses the bean curve, recorded heat, fan and drum. The app log does not establish cooling state. Move the timeline slider to inspect a sample. Recorded RoR may differ from a smoothed graph. The import is for review and tasting notes; it does not change PID settings or start a roast.

1. Exit the old Cubean Connect using **Exit** near the Windows clock. Extract this complete ZIP into a new folder, keeping the old folder as a fallback. Run **CubeanConnect.exe** from the new folder and click **Connect**. Replace the old shortcut using **Add desktop shortcut** if needed. Existing connection settings, saved credentials and the roast database are reused.
2. Click **Learning review**, or open http://127.0.0.1:8880/review on this PC. If the roast is already listed, choose **Review roast**. Otherwise click **Import roast**.
3. With the screen idle, pick **From Cubean** to list the SD files, then choose one. Filenames are random, not dates. Check the bean name, weight, time, curve and milestones before saving. The list only refreshes on request; if a just-saved roast is missing, click **From Cubean** again.
4. Alternatively, in the screen's web dashboard use **History → Download**. In Learning Review select **Choose JSON file** and open that original JSON. This option works without fetching from the screen. Supported files: Cubean SD schema 2 and the Cubean app format above, at most 2 MB. Profiles, calibration JSON and generic Artisan files are not supported.
5. Choose **Add to Learning Review**. Add tasting notes, rate your cup, or export the evidence. A preview expires after ten minutes. Reimporting the same data reopens its saved entry without replacing feedback. A separately observed live session is kept separate because the SD file has no reliable boot/session identifier.
6. Eligible recordings also offer **Create saved-roast draft**. Review the draft before using it. Incomplete or out-of-range logs remain reviewable but cannot create drafts. Imported roasts never establish PID performance or count as observed automatic profile runs. Their timestamp in the database is the import time, not a measured roast date.

Direct SD access uses short HTTP reads only on request, with no extra persistent dashboard or WebSocket. If the screen is unreachable or the identity check fails, use a file you already downloaded. No heating, profile staging, saved settings or on-screen history changes are part of an import.

**Learning review** opens `http://127.0.0.1:8880/review`. While connected, the companion continuously records/analyses locally without ChatGPT polling. It never applies a learning proposal or starts a test by itself.

## First use

1. Extract the entire ZIP to a permanent folder, such as Documents\Cubean Connect. Do not open the executable inside the ZIP.
2. Close the two old Cubean PowerShell windows once, so they release the connection ports. This does not stop or change a roast on the controller.
3. Double-click **CubeanConnect.exe**. It uses the Python installation already on your PC. Python 3.11 or newer, including the Python launcher and Tcl/Tk, is required.
4. The app imports the screen address from the earlier package in Downloads and the tunnel ID from your existing `cubean-roast` profile when available. If needed, use **Find screen**, select your screen, or type its Network-page IP.
5. Open **Connection settings**. Enter your full OpenAI runtime secret once and select **Remember key securely on this Windows account**. Reuse your existing tunnel and ChatGPT plugin. The key needs Tunnels Read + Use. Its full value is available only when first created or from your own saved copy.
6. Click **Connect**. The first connection prepares a private Python environment automatically and needs internet access to install the pinned dependencies. Allow a few minutes; subsequent launches reuse it.
7. Use **Add desktop shortcut**. Keep the app folder in the same location afterward.

For later use: open the desktop shortcut and click Connect. Optional settings can start the app at Windows sign-in and connect automatically. These options restore connections only; they never start preheat or replay a roast command.

**Open roast dashboard** opens the screen's existing web controls. **Open ChatGPT** opens ChatGPT; select `@Cubean Roast Control` when asking for fresh readings or actions. A successful ChatGPT status call remains the end-to-end check.

## Connection display

- **Screen:** the configured screen answered through the MCP bridge.
- **Temperature:** shown only when the screen reports a fresh reading. Missing BT remains a separate amber state, even when the tunnel is connected.
- **ChatGPT tunnel:** green only after a recent successful OpenAI poll. A running process, ready flag, or connected log stream alone does not turn it green.
- Heat, fan, drum and cooling values are controller settings, not measured actuator feedback.

Normal control still follows the screen's interlocks. The desktop window reads status and manages connectivity; its Learning review page records notes and prepares drafts without actuator commands. Use the screen, its dashboard, or explicitly requested ChatGPT controls to roast.

## Closing, disconnecting and reconnecting

Closing the window keeps the app available near the Windows clock when the tray icon is available. Double-click or right-click the icon to reopen it, disconnect, or exit. If the tray is unavailable, closing minimizes the app to the taskbar instead.

**Disconnect** and **Exit** stop only the background processes started by this app. They do not stop the roast or change the screen's settings. The computer must remain awake and connected to both the screen's network and the internet for ChatGPT access.

The app reconnects after ordinary network interruptions without replaying adjustments. If a saved screen disappears, it periodically searches nearby private /24 networks for the same device identity. A different or ambiguous screen is never selected automatically. Find screen is available when disconnected for an explicit device change. Discovery examines up to three nearby private /24 networks; routed or unusual networks may require manual IP entry.

## Storage and privacy

- Non-secret preferences and the private Python environment are in `%LOCALAPPDATA%\CubeanConnect`. Roast/model/calibration evidence and taste notes are in its `roasts` subfolder. Back up the whole folder after exiting the app.
- The runtime key is stored only when requested, using Windows Credential Manager under `CubeanConnect/OpenAI/runtime-key`, scoped to this Windows account on this PC. It is passed to the tunnel through the child-process environment, not command arguments, shell history or JSON settings.
- **Forget saved key** removes that credential. Expired or revoked keys must be replaced.
- Recent diagnostics are held in memory and redact key material. They are not automatically written to disk.
- The app uses the official OpenAI tunnel client v0.0.23, included with its original license notices. It does not expose the controller's unauthenticated endpoint to the public internet.
- Automatic startup is off by default. Enabling it adds one current-user Windows Run entry; disabling it removes that entry. No administrator rights are needed.

## Troubleshooting

| Message | What to do |
| --- | --- |
| Another connection is already running | Close the earlier Cubean terminal windows or the other desktop instance, then Connect. The app does not kill unrelated processes. |
| Key rejected | Replace the full secret in Connection settings. Do not copy a shortened listing or tracking ID. |
| Access denied | Check Tunnels Read + Use and that the runtime key belongs to the tunnel's organization. |
| Waiting for BT | Check the physical roaster/sensor connection and the screen's live BT. The network connection can be healthy while temperature data is missing. |
| Different screen answered | Use Find screen to explicitly choose the intended screen. |
| Screen not found | Check that the screen and PC can reach one another. Enter the current IP from the screen's Network page if discovery does not find it. |
| Python launcher not found | Install Python 3.11+ from python.org with launcher and Tcl/Tk support. You can reuse the Python installation from the previous Cubean package. |
| First setup fails | Open Details for the dependency/network error. The first connection requires access to the Python package index. |

## Validation and limitations

The Windows GUI executable is built for x64 Windows 10/11. This is an unsigned development build. Its companion code and loopback integrations were tested on Linux; native Windows Credential Manager, tray, startup and executable launch still require verification on the Windows PC. No firmware flash or physical roast adjustment was performed for this desktop release.

Existing 0.9.2 history imports still work. RoastSense requires screen version 0.9.3 or newer. The MCP calibration interface is unchanged from 0.2.0. Use the 0.10.0 screen or its own web page for supervised calibration, confirmation and the complete calibration export.

## Source and rebuild

Python source and tests are included. The native launcher source is `native/launcher.c`. It launches the included Python GUI without a console and does not contain credentials. A reproducible build with Zig 0.13.0 is:

```text
zig cc -target x86_64-windows-gnu -Os -municode -Wl,--subsystem,windows native/launcher.c -o CubeanConnect.exe -luser32
```

Run tests in a Python environment with `requirements-test.txt` installed: `python -m pytest -q`. UI tests require a display. Tests use simulated controllers and fake keys; do not point them at a real roaster.
