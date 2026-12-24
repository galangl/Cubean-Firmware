# VIEWE S31 Full 0.11.10-stune1

Experimental build based on 0.11.9-fc6-web1. Use only on the existing VIEWE S31 Full layout. The OTA is an application image for the Update page. Refresh the dashboard after reboot. The default selection remains Standard PID_v1. No calibration starts at boot.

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
