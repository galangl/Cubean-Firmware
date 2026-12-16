# S31 restart checks for VIEWE Full 0.11.1

## While the controller is unstable

Keep heat off. Verify the equipment locally. A frozen or disconnected page can still show the last reported values. Do not repeat an uncertain action, run a hot test or start a firmware update to diagnose the connection.

## Capture a new event without operating the roaster

1. On a cool, idle setup, use **Settings → Diagnostics** on the touchscreen or **Update → Download restart report** on the dashboard. Save the first report before updating or power cycling.
2. Record the time when the screen goes black, the startup logo appears or the connection drops. If the dashboard stays open, watch the connection message after it returns. The **Update** tab shows the boot ID, uptime, current reset reason and counts observed by this page. Reloading the page clears its counts.
3. Download another report on recovery. Compare the top-level boot ID and uptime. On 0.10.0 use the screen's **/api/network** bootId and uptimeSeconds for the same comparison. Keep the network response private. It contains device and network identifiers.
4. A changing boot ID on the same device indicates a new boot. The same ID and advancing uptime indicate a connection interruption while the S31 continued running. With no reply, the boot is unknown. A missed reply alone cannot locate a network problem or exclude a separate display fault.

## What changed in the browser

The dashboard continues polling live status. It skips a second detail request when the Assist panel is hidden and there is no saved profile to draw. A missing details reply is marked in Roast Assist. Use **Refresh details** to ask again. An interrupted data export is reported separately.

An unanswered Roast Assist action produces a persistent warning and is never replayed. Check the touchscreen. When the screen reports the exact same operation ID on the same boot, the page shows the reported result. Otherwise the review button clears only the warning. It sends no command. STOP remains a separate control. An update or reconnect clears old review checkboxes and pending detail requests.

## Reading a report

| Field | Meaning |
| --- | --- |
| bootId, uptimeMs, resetReason | Current S31 boot and how it began. |
| previousBoot | The last available retained snapshot from the preceding boot. An OTA restart request followed by a software restart is consistent with an update. |
| lastUnexpectedReset | A separately stored event that can survive a later software restart or power cycle. It can predate the installed version. |
| traceAvailable, beforeReset | A missing trace leaves the previous firmware, actions and timing unconfirmed. A CPU lockup classification alone does not identify the failing code. |

The firmware records up to eight recent actions plus sampled controller state. It does not capture a crash backtrace. An interrupted write, loss of power or early failure can leave no retained record. The device saves an unexpected reset to NVS once when possible. A RAM-only report should be saved before power-off. The diagnostic file excludes Wi-Fi credentials, IP configuration and roast notes. A full USB installation erases the saved settings and diagnostic history.
