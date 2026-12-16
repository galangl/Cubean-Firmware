# Cubean VIEWE S31 Full v0.11.1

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

## Supported board

**VIEWE PLCM-UES31S043H800V480C-U**, ESP32-S31-WROOM-3-N16R16V, 4.3-inch 800 × 480 ST7262 display with GT911 touch. Do not flash this image onto a Waveshare, ESP32-S3, or another VIEWE model.

## Roaster wiring

| VIEWE H1 header | Function | Connect to |
| --- | --- | --- |
| Pin 8, GPIO33 | UART1 TX | Roaster RX |
| Pin 10, GPIO34 | UART1 RX | Roaster TX |
| Pin 5 or 6, GND | Signal ground | Roaster signal GND |

Use 3.3 V-compatible TTL signals, **9600 baud, 8N1**. H1 numbering/orientation must match the board drawing. This is not the RS485/CAN terminal and not USB-A. Cross TX/RX and share signal ground. Use the VIEWE as the replacement controller: the original panel must not drive the command wire simultaneously. There is no original-panel monitor input in this port.

Keep the separate USB power arrangement. Use the board's USB-C power input with its 5 V selection jumper set appropriately. Connect TX, RX and ground only to the roaster; leave its power conductor disconnected unless that power wiring has been independently verified.

## Upgrade from Full 0.8.0, 0.9.0, 0.9.1, 0.9.2, 0.9.3, 0.9.4, 0.9.6, 0.9.7, 0.10.0, 0.10.1 or 0.11.0

Finish cooling, select **Connect → Standalone** and turn the outputs off. Open the screen's web dashboard and choose **Update**. Upload **firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin** and leave power connected. Confirm **0.11.1-viewe-full** after reboot, then refresh the browser. This upgrade uses the existing Full partitions and settings. Do not use the merged USB image on the Update page.

## Mount the display upside down

1. While idle in Standalone, open **Settings → Display options** on the VIEWE.
2. Under **Screen orientation**, tap **Flipped (180°)**. Both the picture and touch locations change immediately, including the graph, keyboards, idle animation and all themes.
3. Tap **Keep** on the rotated screen within 15 seconds. **Screen orientation saved** confirms the write. No extra Save or reboot is needed. Tap **Revert**, or wait without touching, to discard the preview. If roaster activity starts during the preview, it cancels automatically.
4. To undo a saved flip, repeat with **Normal (0°)**. The web interface stays upright and the wiring stays the same.

Before roasting, with outputs off, check the corner controls (Roast, INFO and Back to settings) and restart the screen once to verify your choice on the physical panel. The factory default is Normal.

Read **ROAST_ASSIST_GUIDE.md** for calibration, profile following, Windows/Pi recording and learning.

## First installation

This full edition needs a **USB installation first**, including when moving from VIEWE Touch/MCP 0.7.x. Its bootloader enables OTA rollback. A full install resets saved settings/Wi-Fi; SD files are not erased.

1. Finish cooling, switch all outputs off, power down and disconnect the roaster signal cable.
2. Connect the VIEWE USB-C programming socket (CH340C) to your computer. Extract the complete ZIP.
3. Install the S31-capable flashing tool: `python -m pip install esptool==5.7.0`.
4. In the extracted folder run `python flash.py COM7`, replacing COM7 with the CH340C port. macOS/Linux use the actual `/dev/cu.*` or `/dev/ttyUSB*` path.
5. If automatic boot entry fails, hold BOOT, tap RESET, release BOOT, and retry. BOOT is GPIO61.
6. After restart, the web Update page should show **0.11.1-viewe-full**. Confirm the image stays still and touch targets line up before reconnecting the roaster.

The script writes `firmware/Cubean_VIEWE_S31_Full_v0.11.1_full.bin` at **0x0** with the ESP32-S31 ROM loader. The full image includes the bootloader, partition table, initial OTA metadata and application. Never upload it through the browser. USB-C serial is Artisan in this edition; stop the old Pi observer before connecting it.

## Cold check

With the roaster cold and heat at zero, open **Settings → Diagnostics → RX packets**. Verify increasing valid packets and a plausible BT matching your reference. Then check fan, drum and bean cooling. Missing temperature remains `--` and blocks heating; no temperature is invented. Confirm heat control only after the wiring and temperature readings are correct.

No physical board or roaster was connected during the build. Display stability, touch, real serial/electrical behavior, audio, Wi-Fi/BLE coexistence, SD and real OTA reboot still need your device check.

## Web access and later updates

Open **Connect** to see the hotspot name. Join it with **Capybara1**, then open **http://192.168.4.1**. The web **Network** tab lets you enter home Wi-Fi credentials; they persist across resets and later OTA updates. Screen and web adjustments work together without a Take control step.

After this first USB installation, use **Update → application firmware** and a matching `Cubean_VIEWE_S31_Full_*_ota.bin`. Finish the roast/cooling, select Standalone and turn every output off first. Keep power connected. The app validates chip/project identity before erasing the inactive slot; Waveshare and Touch/MCP images are rejected. Failure keeps the current boot image. A host test cannot guarantee a real radio/flash update; confirm the installed version after reboot.

## Existing roast workflow

PREHEAT opens the 200°C target editor; START applies it. CHARGE returns to manual while keeping the present heat/fan/drum and begins recording. DROP stops heat and starts cooling. Turning COOL off retains the completed graph/timer. PID_v1 and experimental ADRC remain selectable; ADRC needs a measured positive b0. Roast Assist adds a separately started, supervised empty-drum response test and separately confirmed verification; see ROAST_ASSIST_GUIDE.md.

All four themes remain. Settings → Sound has embedded meow/rawr/tone tests; no WAV file is required. VIEWE uses ES8389 and amplifier GPIO47 with I2S BCLK49, WS50, DOUT51. Both speaker channels receive the same cue. Audio errors are reported without deliberately rebooting the roaster controls.

## SD revision

This package retains **GPIO60 active-low SD power**, matching your VIEWE 0.7.2 configuration and its supplied product specification. The newer BSP documents GPIO57 on a different schematic revision. Do not probe or drive both: confirm the board revision before changing `CONFIG_CUBEAN_SD_POWER_GPIO` and rebuilding. A missing/unmounted SD card does not prevent live control. Cards are never formatted on mount failure.

## Build

Use ESP-IDF 6.1.1 commit `051e4c4eb20346e043cdd47bc388fde75ff8af63`, preview ESP32-S31 target. Dependencies are pinned in `dependencies.lock`, with the bundled `esp_lvgl_port` patch. In an activated SDK shell run:

```sh
idf.py --preview build
python tools/make_firmware.py --build build
```

Hardware reference: https://github.com/VIEWESMART/PLCM-UES31S043H800V480C-U
BSP: https://components.espressif.com/components/viewesmart/bsp_ues31s043h800v480c_u/versions/1.0.2
