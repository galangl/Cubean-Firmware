# Cubean VIEWE S31 Full v0.11.1

> GitHub source snapshot: build and rollback binaries and release-archive checksum manifests are kept in the original v0.11.1 release ZIP, not this repository. See [SOURCE_IMPORT.md](SOURCE_IMPORT.md).

**For VIEWE PLCM-UES31S043H800V480C-U with the Full firmware layout.** This development build targets the brief temperature reversal near 78–80 °C. It changes the stock NTC temperature used by the screen, rate of rise (RoR) and automatic controls. The PT100 remains an independent reference. The calibration curves and the 78/80 °C request thresholds are unchanged.

## Install on a stable Full controller

1. Let the roaster finish cooling. Save your logs, stop the probe log, select **Connect → Standalone** and verify all outputs are off locally. If it keeps restarting or cannot stay connected, postpone the update and save the [restart report](DIAGNOSTICS.md).
2. In the dashboard's **Update** tab select only `firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin`. Keep power connected. The merged `_full.bin` is for USB only.
3. Check for **0.11.1-viewe-full** after reboot. Hard-refresh the browser and confirm a fresh, plausible cold BT reading with the outputs off. Check the screen locally after any lost acknowledgement. Do not automatically repeat a command.

## Check the transition

On the S31, open **Settings → Diagnostics → Probe log**. Keep CAN and RS485 disconnected with the MAX31865 fitted. See [probe setup](PROBE_LOG.md) and the [wiring guide](Cubean_S31_PT100_Wiring.pdf). For a supervised, idle comparison use the same probe positions through a gradual **70 → 90 → 70 °C** cycle with external temperature control and the roaster outputs off. Never run the roaster with its stock probe removed. Save the matching `probe_*.csv` and `range_*.csv` from the SD card after stopping the log and shutting down. The [offline viewer](Probe_Review.html) opens the paired `probe_` file.

This build passed software checks. It has not been flashed or tested on physical hardware. The oven air offset, any separate bend near 125 °C and earlier restart reports remain open. See [what changed, test results and recovery](VALIDATION.md).

![Paired probe log in the screen simulator](docs/v0110/screen44.png)

## Other Cubean features

**[Read the ARC first-run guide](ARC.md).** Start in Observer. Use a supervised manual roast to check forecasts. The S31 handles the real-time loop locally. Connect for Windows 0.4.0 fits and checks models between batches. No model is installed by default.

![Simulated Cat Cafe ARC dashboard](docs/v0100/arc-web.png)

![Simulated S31 display under Settings and Roast Assist](docs/v0100/arc-display.png)

For **RoastSense Pro**, use **Connect → RoastSense → Find meter → Connect meter** even during preheat or recording with HiBean. The last verified meter reconnects automatically. [Pairing, live checks and release to other apps](ROASTSENSE.md).

![RoastSense joining a simulated roast, Cat Cafe](docs/v097/page39.png)

**Shared controls:** [HiBean + screen, timed fast preheat and New Roast](HIBEAN_AND_PREHEAT.md).

**Roast Files:** open the new tab on the Wi-Fi dashboard, or **Connect → Roast Files** on the touchscreen. Read [ROAST_FILES.md](ROAST_FILES.md) for Windows, MCP, background curves and reviewed profiles. Saved JSON files stay separate from History.

![Simulated VIEWE color trace](docs/v093/graph-2.png)

![Simulated RoastSense display](docs/v093/meter-3.png)

Firmware for **VIEWE PLCM-UES31S043H800V480C-U**. Roaster UART: **GPIO33 TX / GPIO34 RX, 9600 8N1**. Retains the existing calibration curves, board and display configuration, and partition layout.

Already on Full 0.8.0, 0.9.0, 0.9.1, 0.9.2, 0.9.3, 0.9.4, 0.9.6, 0.9.7, 0.10.0, 0.10.1 or 0.11.0? While idle in Standalone, open the web **Update** tab and upload **firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin**. Check for **0.11.1-viewe-full** after restart. For Touch/MCP 0.7.x migration or a first install, use the USB instructions in [START_HERE.md](START_HERE.md).

See [VALIDATION.md](VALIDATION.md) for software results. The following calibration notes apply only to separate empty-drum testing. Read [ROAST_ASSIST_GUIDE.md](ROAST_ASSIST_GUIDE.md) before starting. The test waits for a stable baseline, applies a limited heat pulse, then observes 20 minutes of heat-off response. It evaluates both phases against withheld data. A supported model still needs your explicit verification command, a passing hold and completed cooling before a separate Save. The default total limit is now 70 minutes, of which the identification heat pulse is at most 10 minutes.

![Default test review, simulated Cat Cafe screen](docs/v092/screen-plan.png)

The original 0.11.0, 0.10.1, 0.10.0, 0.9.7, 0.9.6, 0.9.4, 0.9.3, 0.9.2 and 0.9.1 images are preserved under `rollback/`. Only `firmware/...v0.11.1_ota.bin` is the new browser update. Calibration uses the screen or its refreshed web dashboard and requires the review fields.

On the touchscreen, go to **Settings → Display options → Screen orientation**. Choose **Flipped (180°)** for an upside-down mount or **Normal (0°)** to switch back. Tap **Keep** within 15 seconds to save. Otherwise the previous view returns. The LCD and touch mapping change together across all four themes; the web dashboard stays upright.

![Display options in Cat Cafe](docs/v091/display-options.png)

Existing profile following, saved controller presets and non-calibration companion workflows are retained.

CHARGE stays manual and keeps current heat. Start profile is separate. Manual adjustments pause profile control; explicit Resume uses the current roast time. The accepted controller loop runs on the screen when the laptop disconnects. Startup never restores heat. The operator supervises and physically handles beans.

Existing graph/sliders/layouts, shared screen/web controls, capybara/cat themes and animation, audio, SD history, HiBean BLE, Artisan serial/WebSocket, Wi-Fi, OTA and diagnostics remain. A reported physical DROP/COOL reset is not claimed resolved without hardware evidence.

See [VALIDATION.md](VALIDATION.md) for software results and unverified hardware behavior. All source, tests, dependencies.lock, patched LVGL port, flash helper, full/OTA binaries and checksums are included. Runtime dependencies are fetched by ESP-IDF during a source build.
