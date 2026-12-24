# VIEWE S31 Full 0.11.10-stune3

Experimental build based on 0.11.9-fc6-web1. Use only on the existing VIEWE S31 Full layout. The OTA is an application image for the Update page. Refresh the dashboard after reboot. The default selection remains Standard PID_v1. No calibration starts at boot.

## What changed in sTune 3

If the full and training fits both estimate zero delay, sTune checks the first part of the heat pulse for a sustained rise. It requires at least three quiet readings followed by eight readings above the larger of 0.15 °C and three baseline standard deviations. A line fitted to the rise must have a clear positive slope and extrapolate back to a delayed start. An immediate ramp, a spike or an ambiguous onset leaves the zero-delay rejection in place.

When that check passes, the firmware uses the first sustained crossing as a shared delay and refits gain and time constant separately for both datasets. The usual error, coverage, held-out prediction and parameter checks still apply. The dashboard and JSON export identify this case with `identification.onsetDelaySeconds`. The sTune moving-average delay is a separate estimate. Both timings must pass the simulated hold before review and again on confirmation. The display shows the higher of the two peak predictions for each controller.

The additional fit runs with heat off, within the existing analysis deadline. Standard calibration, heat limits and the separate Verify and Save steps are unchanged.

## Calibration heat step

sTune PI now accepts **5–80%** in whole percentage points. All other calibration methods keep their 5–40% range. The initial step is still 30%. Selecting a step commands that power during the heating pulse after the baseline passes. The step also sets the verification cap and the heat ceiling of a saved preset.

- With the roaster idle and temperature hold off, check **Settings → Advanced PID / ADRC → Limits / target → Heat ceiling (%)**. In the dashboard use **Control → Heat limits**. The firmware will refuse a step above this setting. It never raises this setting automatically.
- Choose **Assist → Calibration → sTune PI (test) → Heat step** and tap **Use in test plan**. The dashboard offers the same choice under **Roast Assist**. Switching to another method clears a step above 40% back to 30%.
- Above 40%, the firmware can end the pulse early based on the observed rate of temperature rise. Unused whole seconds transfer to heater-off observation within the same total time budget. The actual temperature can keep rising after heat cuts out. An 80% step is experimental and has not been validated on hardware.

If BT is less than 2 °C above baseline after 90 seconds at the higher power, the test stops and commands cooling. If cutoff occurs before 150 seconds or 150 heating samples, cooling starts without a candidate. Check the readings. For a short pulse, use a lower step on a subsequent supervised test. Leave the temperature protections in place. Verification at higher power also requires a margin below the trip point for measured sensor noise and model error.

## Supervised empty-drum comparison

1. Start in Standalone, idle, with an empty drum and stable BT at or below 60 °C. On the display select **Assist → Calibration → sTune PI (test)**. On the dashboard use **Roast Assist → Empty-drum calibration → Calibration method**.
2. Review the limits before starting. The default plan uses 30% heater, 30% fixed fan, a 140 °C ceiling, a heating pulse up to 600 seconds and 1,200 seconds of heater-off observation. The test rejects a step above the configured automatic heat limit. Remain with the machine and use **STOP + COOL** to abort.
3. Check **Review / results**. The dashboard compares Standard and sTune PI gains calculated from the same trace. The peaks shown before verification are model predictions. The sTune name NoOvershoot_PI describes a tuning objective. Overshoot can still occur.
4. Only an explicitly confirmed **Verify** applies temporary gains. The default goal is 90 ± 2 °C for 30 continuous seconds. For sTune, predicted peaks above 92 °C block that test. Measured BT above 92 °C ends verification and commands cooling. Changing the target or band moves this threshold. Other methods keep their existing limits.
5. The previous controller is restored after the hold. Wait for cooling to 50 °C or below. Export the calibration JSON on the dashboard for analysis. **Save** is separate and applies the verified preset, including its tested heat ceiling (30% with default settings). Leave it unsaved for comparison only. Use the existing preset rollback while idle to undo an applied preset.

A pass covers the empty drum at the tested temperature and airflow. Higher preheat targets and roasts with beans need separate assessment.

## Implementation and checks

The code in main/vendor/stune is a bounded, allocation-free port of the [sTune 2.4.0 directIP and NoOvershoot_PI calculations](https://github.com/Dlloydev/sTune/tree/94147e1a91036672667f186089614b0db9c525ed). See its MIT license. Standard PID_v1 controls heat with Kd zero. The adapter uses the saved 1 Hz trace, measured elapsed times, a stable starting mean, a noise floor, a falling-slope check and equal numeric input and output spans. The reported sTune time is when the estimate became available in the heating trace. This build retains the complete heater-off phase.

The full heating and decay fit must pass before sTune evaluation. The firmware simulates both gain sets on that independent fit, including measured delay, controller period, heat limit, integer power commands and slew rate. It rejects an unacceptable sTune hold prediction before offering verification and checks it again at confirmation using current BT. Predictions cannot start heating. Neither a failed estimate nor a cancelled run silently substitutes another preset.

The branch workflow runs host simulations and a dashboard test. The simulator covers a slow thermal response, a faster response predicted to overshoot, missing samples, an early cutoff, no heating response, cancellation, an actual out-of-band reading, saving and rollback. It does not establish physical performance.
