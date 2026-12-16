# Cubean 0.11.1 • VIEWE S31 Full

For PLCM-UES31S043H800V480C-U on the existing Full partition layout. Installation: with no active roast, finish cooling, select **Connect → Standalone**, switch all outputs off, then use the web **Update** tab. Choose **firmware/Cubean_VIEWE_S31_Full_v0.11.1_ota.bin**. Keep power connected. Confirm **0.11.1-viewe-full**, then refresh the web page (Ctrl+F5 on Windows). See START_HERE.md for a first installation. Do not use the full image for OTA.

## Check sharing without heat

1. With the roaster empty, cold, idle and heat at zero, select **Connect → HiBean BLE** on the screen. In HiBean choose **Cubean / CUBEAN_ESP32**. You can keep a web dashboard open. Re-select this mode after a reboot.
2. Change the fan on the screen. Check its reading in HiBean. Change the fan in HiBean, verify it on the screen, and change it from the screen once more. Return it to zero. The existing controller also runs the drum with airflow. Confirm heat remains zero throughout.
3. Keep the app connected for at least 30 seconds. The mode should remain HiBean. Selecting the mode and reading status alone do not start the heat watchdog. Starting heat through HiBean does. A real disconnect or more than 15 seconds without a valid HiBean read/control while supervising heat stops heat, starts cooling and returns to Standalone. Reconnecting does not restore heat.
4. If the screen changes but the app sliders do not follow, use **Web → Network → HiBean → App sliders not following the screen?** Confirm the Bluetooth identifier matches the phone scan. On iOS enter the phone's UUID. Download the JSON and use HiBean's custom TC4 import if supported. Import and device-control verification are distinct; verification can operate the outputs. Do not run it during a roast.

The most recent accepted manual heat command determines who supervises heat. Fan changes alone do not take over heat. A local preheat is controlled on the VIEWE. Handing heat back to the screen or web does not disable HiBean. A fault, actual app heat timeout or disconnect requires local recovery. Selecting Standalone explicitly disables HiBean output control. Profile following and calibration retain their separate rules. Artisan remains an exclusive mode.

The stock connection responds to READ with the existing TC4 columns 0, temperature, temperature, heat %, fan % and CRLF. After a stock READ, a subscribed client also receives changed output values, coalesced at 150 ms. These are controller commands, not independent electrical power or fan RPM measurements. The optional [HiBean TC4 format](https://docs.hibean.fun/hardware/tc4-custom-agent) maps these columns and uses READ;POLL at one-second intervals without unsolicited frames. Stock app display behavior and custom import have not been tested on a phone.

## Preheat and hold

![Simulated preheat screen](docs/v095/preheat.png)

Suggested first **supervised, empty-drum** trial, after the cold check: select Cubean PID, verify live BT, set **200°C**, **Fast ramp ON**, **Hold 3 min**. Use the normal fan setting for your machine (firmware minimum defaults to 30%), drum on. The starting readiness settings are **±2°C for 15 s**. Three minutes is a trial setting for comparison, not a measured thermal-equilibrium time or a manufacturer specification. Check the first cold start and a warm restart separately. Do not leave the roaster unattended.

- Fast requests up to 80%, respecting the saved heat ceiling and rate limit. The original ceiling defaults to 70%. **Edit heat ceiling → 80 → Apply & save** if you intend to permit 80% for automatic control. This changes the shared automatic limit, including outside preheat. You can leave a lower limit in place. Web: **Control → Heat ceiling (%) → Apply & save settings**. A 10-point/s slew takes at least 8 seconds from zero to 80%.
- **Start / update preheat** starts heat. Fast mode watches BT rise, hands off once before target and skips the boost on a close warm restart. For both PID controllers, fast mode limits effective gains to 1.6 / 0.055 / 3 and adjusts the approach target for BT trend. It does not overwrite saved gains. Normal preheat uses your original controller settings. Experimental ADRC still needs measured b0; the fast ramp is not calibration.
- At READY the countdown starts. The controller continues regulating. An excursion removes READY but does not silently extend the countdown. Hold can be 1–15 min; 0 uses only the overall preheat limit. The original total limit (default 30 min from initial start, including ramp and hold) wins. Updating the target does not restart that limit. Timeout turns off heat and starts cooling.
- Press **CHARGE** when adding beans: the timer and graph start, control becomes manual, heat stays at the current value and the countdown ends. Manually changing heat exits preheat. A saved plan never starts heating on boot.

## Start the next batch

![Simulated confirmation](docs/v095/restart.png)

For a finished batch use **DROP** as usual. To end an unfinished batch, **STOP + COOL** stops heat but keeps recording. In either case tap **NEW ROAST → Confirm new roast** on the screen or web. This closes any open SD recording without faking DROP, clears the graph and milestones and keeps saved files and the reference. Unsaved data can be lost if no working SD is present. Stop any active calibration or profile first.

Once cooling is actually finished, tap **Finish cooling / COOL off** if shown, then start preheat separately. A safety fault still needs recovery. Do not use New Roast in place of an emergency stop.

![Simulated four-minute example](docs/v095/hold.png)
