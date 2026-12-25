# Cubean sTune5 supervised test

VIEWE ESP32-S31 Full 0.11.16-stune5 builds on FC10. Use Cubean Connect 0.4.8 for the new status fields. The S3 chute firmware, first-crack logic, BT decoder and existing PID presets are unchanged. GitHub Actions produces an **unpaired** S31 test image. Installing that image disables automatic chute operation until provisioned privately.

## Before changing firmware

On the S31 web dashboard, select **Roast Assist → Empty-drum calibration → Export test data**. Export before restarting or running another calibration. The current trace is in memory. Keep the export private.

## Running the test

1. Start with an empty, idle roaster near room temperature and a healthy BT reading. Supervise the full run. Leave preheat off.
2. Under Roast Assist and Calibration, select **sTune PI (test)**. Check the heat percentage on the review screen before starting. The controller uses the reviewed step directly. A controller heat ceiling is an upper bound.
3. Watch the fixed-fan baseline. A complete, consecutive window must satisfy the existing noise and stability checks and a new sTune-only absolute linear trend limit of 0.15 °C/min. The window rolls while heat stays at zero. If settling fails within 300 seconds, the test stops and starts cooling. Allow BT to stabilize before reviewing another run.
4. After an accepted baseline the reviewed pulse, temperature cutoffs, unchanged-airflow observation, training split, prediction limits and simulated hold all still apply. A rejected model supplies no candidate. A successful simulation still requires separate supervised verification, cooling and an explicit save. An empty-drum result covers only the tested conditions.

## Interpreting the result

The single-pulse model assumes the temperature returns toward its initial baseline after heating. An initially cooling drum can bias late predictions. The new rate limit is a preventive engineering choice. Passing it cannot establish equilibrium or guarantee a successful tune.

The dashboard and Connect distinguish reviewed heat, the pulse command and current output settings. These are commands, not measurements of electrical output. The signed baseline trend is positive when BT rises. The signed heater-off bias is prediction minus measured BT in the final 30% of the fixed-fan observation. Positive means the model predicted higher temperatures. That bias is diagnostic only. The original RMSE limits and the separate heating, sensitivity, coverage and safety checks are unchanged.

To examine a saved schema 2 trace offline, run `python3 tools/inspect_stune.py Cubean_calibration.json`. It compares the plan with samples and reconstructs the withheld-phase prediction from the stored training coefficients. It cannot apply settings. Older exports may lack the required diagnostic fields.

## Checks

Run `python3 tools/test_inspect_stune.py` for offline replay tests and `python3 tests/run_range_suite.py` for host tests after resolving cJSON. The branch workflow runs the targeted suites, including tests/stune_baseline_test.cpp, protocol checks, the simulated dashboard and Connect loopback tests. Synthetic checks do not replace a physical test.
