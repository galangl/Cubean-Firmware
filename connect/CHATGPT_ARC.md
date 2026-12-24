# Cubean Roast Control in ChatGPT

Cubean Connect for Windows 0.4.2 · VIEWE S31 Full 0.10.0

The S31 runs the profile and adjusts its outputs locally. ChatGPT can check one live snapshot, review a model, and send individual requested commands. The background recorder has no authority to start a profile. Keep the roaster supervised. Closing ChatGPT or disconnecting the computer leaves the S31 running.

## Connect and verify without heating

1. With the roaster idle, exit the old Connect instance from the Windows tray. Keep its folder for rollback. Extract the whole ZIP into a separate folder. Double-click **CubeanConnect.exe** and verify **0.4.2** in the title. Keep the existing tunnel and settings. If you use a desktop shortcut, refresh it with **Add desktop shortcut**.
2. Click **Connect**. Check the screen ID, firmware and fresh BT. If the tunnel connects but the screen does not, check the S31's power, Wi-Fi and current address. Use **Find screen** to select the correct device. The screen must be reachable from the PC. A connected tunnel alone does not confirm that.
3. Open the existing **Cubean Roast Control** plugin's details in ChatGPT. Refresh the connection and review the available tools. See the [OpenAI guide to managing custom MCP tools](https://developers.openai.com/api/docs/guides/custom-mcp-server). If tools are managed by your workspace, the plugin manager may need to enable the new operations.
4. Ask **“@Cubean Roast Control, check the Connect version, S31 firmware, current ARC mode and BT. Don't change anything.”** Check for Connect 0.4.2 and VIEWE Full 0.10.0. Verify that **review_arc_profile** is available. Older Full firmware may support basic requests without ARC. This ZIP does not install firmware.

## How to ask for help

| What you need | Example request | Effect |
| --- | --- | --- |
| Observe a manual roast | “Where am I relative to my curve now and in 30 seconds? Advice only.” | Reads the live probe, plan, forecast and controller mode. |
| Check an active run | “Is Hybrid adjusting my exhaust right now? Show the current heat and fan corrections.” | Separates selected mode, forecast source and corrections. |
| Check learning | “Check the ARC evidence for my latest completed 200 g Antigua roast.” | Reads the saved model and any reasons it failed the separate-batch test. |
| Load only | “Load the model I just reviewed for that batch. Leave the outputs alone.” | Rechecks the selected recording and replaces the model in S31 RAM while idle. |
| Review a potential start | “Check the staged profile for Predictive Heat and show any blockers. Don't start.” | Reads the actual recipe, current limits, model, charge reading and session. |
| Pause | “Pause the running profile.” | Disarms ARC. The current heater setting can remain in effect. |
| Check after a manual change | “Check what is still running and whether the profile is paused.” | Only reads the current state. |

## Supervised ARC start

Start with an ordinary manual roast in **Observer**. Keep Connect open from before CHARGE until after DROP. Save the bean name and green weight before roasting. A model requires at least two comparable live recordings and a passing prediction test. A history import is useful for replay only. See [ARC.md](ARC.md) for eligibility, limits and the web dashboard workflow.

For a later supervised run, stage the reviewed profile and load the reviewed model while idle. The load operation uses a recording ID and model ID from this computer's evidence. It accepts no raw coefficients from chat. If you used the dashboard to load a model, verify its source yourself. The screen reports a summary and model ID, which cannot authenticate a file.

Physically charge the beans, mark CHARGE, and review the requested mode in ChatGPT. Check the batch, model, charge temperature, profile, current point, heat and temperature limits and controller settings. The model's charge reference must be within 5 °C. A software check cannot confirm that the machine or operator is ready.

Only when present, supervising and ready to start, use an explicit request such as **“I've reviewed this profile and model, charged the beans and I'm supervising at the roaster. Start the reviewed Predictive Heat profile now.”** For Hybrid, request that mode by name after reviewing Hybrid. A load or review alone never starts a profile. Normal Start and Resume use standard profile control.

The S31 can start applying the scheduled heat and fan immediately. Predictive corrections require enough history, at least 120 seconds after CHARGE, and conditions inside the model's learned range. Until then, the standard profile can be active even when the selected mode says Hybrid. The forecast assumes unchanged commands when a model is in use. The simple trend extrapolates recent BT. Positive gaps mean above target.

- **Predictive Heat** permits up to three percentage points above or below the standard heat request, inside the profile's trim, ceiling and rate limits. The fan follows the schedule.
- **Hybrid** also permits up to two additional exhaust points from marked Dry end until marked FC start, with a supported fan model. Keep milestones accurate.
- A manual heater, fan or drum adjustment pauses a running profile and disarms ARC. Pausing can leave heat on. **Resume** returns to standard control at the current time. For a problem use the local controls and the machine's emergency procedure. A remote stop depends on connectivity. STOP + COOL and DROP are distinct actions. You physically unload the beans.

## What the plugin checks

A start review binds the mode, session, model summary, staged points, settings, batch and control revision. A separate one-use status key expires in 30 seconds. ChatGPT passes those values internally. An edit to the plan or controls requires a new review. After a rejected request, resolve the stated issue first. For a timeout, uncertain outcome or missing readback, inspect the controller before another command. Connect does not automatically repeat a write.

The model is cleared on STOP, DROP, profile end or restart. To return to a previous Connect version, exit 0.4.2 while idle, reopen the retained folder and refresh the plugin connection. Existing recordings stay in the same per-user database.
