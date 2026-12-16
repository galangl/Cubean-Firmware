# COFFLOL RoastSense Pro · Cubean

VIEWE Full 0.11.1 · Cubean Connect for Windows 0.4.0

**One Bluetooth connection:** the VIEWE reads the meter. Windows and the web dashboard get those readings through the existing Cubean connection. No Windows Bluetooth pairing, extra driver, COFFLOL account, new tunnel or additional dashboard tab is required. The screen can log a roast on its own with a working SD card.

## Install

1. For a VIEWE PLCM-UES31S043H800V480C-U with Full 0.8.0 or 0.9.0–0.9.4, 0.9.6, 0.9.7, 0.10.0, 0.10.1 or 0.11.0 already installed: finish cooling, go to Standalone and switch off all outputs. Use one dashboard tab. Under **Update** upload `Cubean_VIEWE_S31_Full_v0.11.1_ota.bin`. Leave power connected and confirm **0.11.1-viewe-full** after reboot. Refresh the dashboard with Ctrl+F5. The full USB image is not an OTA file. See the firmware's START_HERE.md for the first USB installation or migration from Touch.
2. On Windows, exit the old Cubean Connect from the system tray. Extract the new ZIP to a separate folder, keep its files together, open **CubeanConnect.exe** and click **Connect**, then **Learning review**. The existing database, connection settings and stored credentials are reused. Use **Add desktop shortcut** to update an old shortcut.

## Pair once

1. Turn on the RoastSense Pro and release it in COFFLOL and Artisan. Close those apps if they reconnect on their own.
2. On the VIEWE tap **Connect → RoastSense → Find meter**. Give a manual search about five seconds. If several addresses appear, select yours with **Next**. Tap **Connect meter**. The VIEWE verifies the COFFLOL service, writable notification characteristic and subscription before remembering the meter.
3. For a first check, use an empty, cool roaster with heat off. Tap **Live check**, confirm Agtron and the advancing meter time, then tap **End check**. This check starts only the accessory. Run it again if needed during preheat. **CHARGE** starts recording. If you connect during a recording, measurement joins it automatically; do not press CHARGE again.

There is no need to switch from HiBean to Standalone just to pair. Pairing is paused during maintenance (including OTA), faults, active calibration or original panel activity. Firmware updates still require a cool, idle roaster with Standalone selected and all outputs off.

![Paired during preheat, simulated Cat Cafe display](docs/v097/page38.png)

## Reconnect and release

- **After a dropout:** The VIEWE retries the last verified address and address type only. Short searches back off from 3 to 60 seconds. If you prefer not to wait, choose **Find meter**. If the meter changes its Bluetooth address, manually select it again. It will not be replaced by a similarly named device automatically.
- **After a normal restart:** The screen waits at least ten seconds before looking for the saved meter. It restores no roast, heat setting or Live check. The first connection after upgrading from 0.9.6 is manual because the older release saved no meter address.
- **To use another app:** Select **Disconnect** or **Stop retry** to forget the meter and release it. To re-enable automatic reconnect, select it again. Changes take effect immediately in RAM; the VIEWE writes them to flash only when the controller is idle, unarmed, all outputs off and recording finished. Wait for the pending save message to clear before powering down. If power is lost first, the previously saved choice may return.
- **If no measurement arrives:** Confirm that the meter is awake and no other app has reclaimed it. During a roast, fresh readings will resume at the current Cubean time. After 12 seconds without readings during recording the controller also recovers a silent connection by closing and retrying it. Any missing samples remain gaps. For a disconnected Live check, tap Live check again once ready.

![Reconnect screen with simulated data](docs/v097/page40.png)

## During a roast

**DROP** ends meter recording. The purple line is Agtron on the numeric left scale, not temperature. Tap the Agtron button to inspect the meter. Use the VIEWE roast timer for alignment, since the accessory timer can restart after a dropout. Independent meter traffic never changes heat supervision; a real loss of HiBean while supervising heat still triggers its safety response.

- The six fields are Agtron, crack signal, yellow signal, distance (mm), color RoR and the meter's own elapsed seconds. Color RoR is not temperature RoR. Crack and yellow are device signals; they are not automatic FC/DE labels, counts of beans, or level thresholds.
- Optical readings never change heat, fan, PID, ADRC, BT, profiles, roast events or safety limits. No automatic tuning is inferred from color. The reported values are not a substitute for calibrated physical measurements.
- The VIEWE marks telemetry stale after 2.5 seconds without a valid reading. It stores the latest new measurement at each roast sample and retains the peak crack signal in that interval. Gaps stay empty. Windows reads the existing observer cache. Current readings may lag the meter by a few seconds. Disconnecting Windows does not change the on-screen recording.
- In **Learning review**, open a saved roast, move the timeline slider, or export the evidence. Use **Import roast → From Cubean** or **Choose JSON file** for completed SD logs. Earlier files still work without this extra channel. Prior COFFLOL or Artisan files are not converted by this release.
- ChatGPT with the Cubean plugin can read the new fields through **get_roast_status**, **get_recent_roast_data** and **get_saved_roast** with samples. Example: “Read Cubean and RoastSense without changing anything. Compare the last minute of Agtron with BT and RoR.”

## Data and compatibility

Firmware sends an optional `roastSense` object via the existing web socket, with a state, live values if fresh and sparse rows for the same page as the primary samples. SD schema 2 keeps its eight-column `cubean_rows` intact and adds `cubean_roastsense` only when data exist. Each row is [Cubean seconds, Agtron, crack signal, yellow signal, distance mm, color RoR, meter seconds]. Live values omit Cubean seconds. Windows stores these separately and labels them `roast_sense` in exported evidence.

Designed for the COFFLOL RoastSense Pro BLE messages in the supplied Artisan 4.2.1 build (12- and 14-byte measurement payloads). This is a direct COFFLOL integration, not the LeBrew RoastSee NEXT driver. No vendor app or installer is included. Software tests use synthetic data; actual Bluetooth pairing, optical accuracy, board operation, OTA reboot and native Windows startup need a hardware check.
