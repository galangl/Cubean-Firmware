# Network — Cubean VIEWE S31 Full 0.11.1

Full 0.8.0 and 0.9.0–0.9.4, 0.9.6, 0.9.7, 0.10.0, 0.10.1 or 0.11.0 can upgrade by OTA. A first install or Touch/MCP migration needs USB; see START_HERE.md.

## Hotspot and home Wi-Fi

Open Connect on the screen. Join the shown Cubean hotspot with **Capybara1** and browse to **http://192.168.4.1**. No pairing key is required. With no active roast and every output off, open Network, enter the home SSID/password and choose Join network. The hotspot remains available. Open the displayed home IP from a device on that network. Credentials survive resets and OTA updates, but a full USB install resets them. A router may assign a different address after reboot.

## Control

Screen and web controls work simultaneously in Standalone without Take control/Release. Stale web edits are rejected after a newer screen/browser command. Closing the browser leaves the standalone roast running. Reconnecting only reads state and never replays controls.

Select **HiBean BLE** from Standalone to share manual control with the screen and web. [See mode selection, app feedback and disconnect behavior](HIBEAN_AND_PREHEAT.md). A screen/web adjustment still returns Artisan to Standalone. Temperature, fault and maintenance checks still apply.

The dashboard has Roast (graph/buttons/sliders/milestones), Control (PID/ADRC/preheat), History, Network, Update and Roast Assist tabs. The layout editor moves groups into compatible predefined areas and saves the arrangement in that browser. All four themes are supported.

## Artisan

Select Artisan Wi-Fi on the screen and use `ws://<device-IP>/artisan`. USB-C through CH340C offers the existing Artisan serial interface at 115200 8N1. Use Cubean Connect 0.3.0 over LAN for MCP. The separate old serial Pi observer protocol is not published. HiBean BLE uses the existing BLE mode.

## OTA and restart reports

For later updates use this edition's `_ota.bin` through Update after finishing cooling and stopping all outputs in Standalone. Never upload `_full.bin` or a Waveshare/Touch-MCP application. The browser verifies the installed version and image hash after restarting. Use Update → Download restart report if an unexpected reboot occurs.

The recovery CLI `python tools/ota_update.py http://<device-IP> firmware/<matching-file>_ota.bin` uses the same device-side guards. It does not bypass a busy/fault state.

The local dashboard uses HTTP/WebSocket with no application login, as requested. Other devices on the same network can operate it; keep it on your trusted network. The WPA2 hotspot password does not restrict devices already on your home LAN.
