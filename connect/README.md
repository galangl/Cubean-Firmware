# Cubean Connect 0.4.4 source update

For Windows users with the matching 0.4.2 distribution, exit Connect while idle. Copy that distribution to a new folder and overlay this directory, retaining the original bin directory, icon and launcher. The old checksum files describe only the original distribution. Run CubeanConnect.exe from the new folder and check the title for 0.4.4. No settings or credentials are included. The following notes refer to the packaged release.

# Cubean Connect for Windows v0.4.4

A desktop launcher for the Cubean VIEWE S31 Full controller and its private ChatGPT tunnel. It uses the working Cubean MCP bridge, adds a connection window, and runs both background programs without terminal windows.

## Firmware compatibility in 0.4.4

Connect recognizes VIEWE Full 0.11.10-stune1 through stune4, 0.11.9-fc6 and fc6-web1, 0.11.11-fc7 0.11.12-fc8 and 0.11.13-stune4-fc9. Earlier supported builds remain recognized. This update changes version recognition only. Run sTune on the controller. Update Connect with the roaster idle.

To update, **Exit** the previous Connect from the Windows system tray, extract this entire ZIP into a new folder, open **CubeanConnect.exe** there and confirm **0.4.4** in the title. Click **Connect** using the existing screen address and saved connection settings. Refresh the desktop shortcut through **Add desktop shortcut**. Existing history, tunnel settings and stored credentials continue to use the same per-user locations.

## Adaptive Roast Control

Read [ARC.md](ARC.md) before the first test. Exit the previous tray instance, extract this ZIP into a new folder and launch CubeanConnect.exe. Connect to the same VIEWE. **Learning review → Review roast → Replay 30 s forecasts** works with existing history. Live ARC control needs VIEWE Full 0.10.0 and a separately reviewed model and profile. Observer is the default.

![30-second trend replay using the 200 g Antigua recording](docs/arc/antigua.png)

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
- The app uses the official OpenAI tunnel client v0.0.22, included with its original license notices. It does not expose the controller's unauthenticated endpoint to the public internet.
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

See `docs/VALIDATION.md` and `docs/test-results.txt`. The Windows GUI executable is built for x64 Windows 10/11. This is an unsigned development build. Its companion code and loopback integrations were tested on Linux; native Windows Credential Manager, tray, startup and executable launch still require verification on the Windows PC. No firmware flash or physical roast adjustment was performed for this desktop release.

Existing 0.9.2 history imports still work. RoastSense requires screen version 0.9.3 or newer. The MCP calibration interface is unchanged from 0.2.0. Use the 0.10.0 screen or its own web page for supervised calibration, confirmation and the complete calibration export.

## Source and rebuild

Python source and tests are included. The native launcher source is `native/launcher.c`. It launches the included Python GUI without a console and does not contain credentials. A reproducible build with Zig 0.13.0 is:

```text
zig cc -target x86_64-windows-gnu -Os -municode -Wl,--subsystem,windows native/launcher.c -o CubeanConnect.exe -luser32
```

Run tests in a Python environment with `requirements-test.txt` installed: `python -m pytest -q`. UI tests require a display. Tests use simulated controllers and fake keys; do not point them at a real roaster.
