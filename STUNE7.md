# Manual thermal model · VIEWE S31 Full 0.11.18-stune7

Use Cubean Connect 0.4.10. The public OTA is unpaired. Preserve a private paired build for ESP-NOW chute operation. Export any current calibration before restarting. The trace lives in RAM.

On the S31 web dashboard open empty-drum calibration and select sTune. Under Manual sTune model enter gain in °C per percent, tau in seconds and delay in seconds. Alternatively load a small JSON object with numeric gain, tau and delay fields. Loading the values only fills the form.

* For a new supervised empty-drum test, check Use these values and review the plan. Start runs the normal heating pulse.
* Following a failed fit in this firmware session, wait for cooling to finish and return to idle. Recheck retained trace needs the same run, sufficient time left, healthy telemetry and confirmed supervision. It starts the fan and drum with heat off. It cannot recover a previous boot. Only a single retry is allowed.
* A manual delay cannot replace missing evidence. A boundary fit can be constrained to a measured onset only with a matching manual delay within two seconds. The firmware checks the independent fit, manual model errors, held-out data and PI forecasts. A rejection keeps the old settings.
* Review the proposed Manual PI gains separately from the independent sTune estimate. Verification is a separate heated operation. Supervise throughout. Save only after verification and cooling. Rollback restores the preceding saved preset.

No remote MCP model writes are added.
