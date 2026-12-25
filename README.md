> **[FC10 first crack detection and telemetry](FC10.md)** for VIEWE S31 Full 0.11.15-fc10 and Windows Connect 0.4.7. The public build is unpaired. Older release notes follow.

> **Development branch** — [sTune4, Connect 0.4.3 and S3 chute build notes](STUNE4.md)

# VIEWE S31 Full 0.11.8-fix1 — Corrected BT only

See [START_HERE.md](START_HERE.md) for the single decoder, CSV changes and optional reference tests. Older release notes follow.

# Cubean VIEWE S31 Full v0.11.3

First crack now opens a **cracked-bean popup on the touchscreen and Wi-Fi dashboard**, with **“Tap FC START to mark it”**, **Mark FC START** and **Dismiss**. It stays visible across pages until you respond or the alert is no longer valid. Marking records your tap time and starts development timing. Detection alone never marks FC. STOP + COOL remains available.

Download roast recordings from the Cubean Wi-Fi dashboard: **Roast Files → Roast recordings → Download WAV**. The same row offers **Crack CSV** and **Roast JSON** when those files exist. Existing FC2–FC4 recordings on the SD card work without conversion.

For **VIEWE PLCM-UES31S043H800V480C-U, Full firmware layout**. Built on FC4, retaining its first-crack meter, optional recording, HiBean, shared screen/web controls, RoastSense, controller behavior and calibration.

## Update an existing Full controller

1. Finish cooling, use **Connect → Standalone**, and turn all outputs off.
2. Open the dashboard’s **Update** tab and select `firmware/Cubean_VIEWE_S31_Full_v0.11.3_ota.bin`. Keep power connected.
3. Verify **0.11.3-viewe-full** after reboot. Refresh the dashboard so the new recording section loads.
4. Open **Roast Files → Roast recordings**. Download the WAV and matching CSV for your last recorded roast.

Enable **Settings → Sound → Crack assist** after reboot for the popup. The detector and its thresholds are unchanged from FC4; the new image and explicit prompt appear for its confirmed candidate cluster, not each isolated pop or a partial percentage.

The `_full.bin` is only for USB installation. See [START_HERE.md](START_HERE.md). No controller has been flashed as part of this release.

## Recordings

Files remain at the top level of the microSD card, such as `roast_12345678.wav` and `roast_12345678_fc.csv`. Downloading neither deletes them nor starts recording. Recording still requires **Settings → Sound → Roast audio → Record next roast** before CHARGE. Wait for **Saved to SD** after DROP.

Downloads are unavailable during a roast, heating, calibration, recording finalization or an update/network change. A new roast stops an ongoing download; retry afterward. Cooling alone does not prevent downloading once the recording is saved. The dashboard and controls remain available during transfers.

[Download instructions and limits](RECORDING_DOWNLOADS.md) · [First crack and recording guide](FIRST_CRACK.md) · [Validation](VALIDATION.md)

This build passed software tests; microphone, SD-card performance, Wi-Fi speed and OTA/reboot on the physical VIEWE require an on-device check.
