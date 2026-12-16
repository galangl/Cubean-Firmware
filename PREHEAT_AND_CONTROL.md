# Preheat and controller setup — VIEWE Full 0.11.1

For VIEWE PLCM-UES31S043H800V480C-U. All four themes use the same controls.

## Preheat, then charge

1. Check the live BT reading. The firmware checks temperature automatically; there is no Confirm BT button or manual confirmation step.
2. Press **PREHEAT**, immediately before CHARGE on both the touchscreen and the web Roast page. Opening this screen does not start heat.
3. Use **200°C**, a preset (180/200/210), or enter a custom target from **80 to 220°C**. Press **Start / update preheat** on the screen or **Start preheat** on the web.
4. The selected temperature controller regulates heat, starts the drum, and raises fan to at least the configured minimum (initially 30%). A higher existing fan setting is retained. The roast timer and recording do not start or reset.
5. **READY** means measured BT has stayed within the configured band (initially ±2°C) for the dwell time (initially 15 seconds). It is a sensor-based indication, not proof that the drum has reached thermal equilibrium. The default hold starts at READY and ends three minutes later with heat off and cooling on unless you CHARGE or cancel first. See [Fast ramp, limits and restart](HIBEAN_AND_PREHEAT.md).
6. Press **CHARGE** when you load the beans. **Automatic preheat turns off; the current heat percentage, fan and drum are retained.** The new roast timer, graph and recording start. Subsequent heat control is manual.

The last successfully started preheat target is saved. Its first-install default is 200°C; the ordinary temperature-hold target is a separate existing setting. Temperature inputs here are explicitly in Celsius, even when roast readings use Fahrenheit.

Opening, closing, or editing the target dialog does not start heating. Closing it also does not cancel an active preheat. Use **Cancel preheat / heat off** to turn heat off while retaining fan and drum, or **STOP + COOL** to start cooling. A STOP button is inside the web dialog as well as in the fixed page header.

Manual heat adjustment ends preheat and applies the requested heat. Changing fan above its minimum retains preheat and restarts the readiness dwell. A positive fan request below the configured minimum is rejected. Setting fan or drum to zero cancels preheat and heat. This does not change the existing protocol rule that an active fan also drives the drum.

An active preheat reaches its time limit 30 minutes after initial start by default, including the ramp, stabilization and hold, then turns heat off and starts cooling. It also stops and faults if measured BT exceeds target +20°C or the automatic-control limit of 240°C. Missing temperature, sensor faults, original-panel activity, and emergency stop keep their existing protections. Heat does not restart automatically. There is no Ack Fault button.

After a fault, temperature updates must remain fresh and below the restart limit for three continuous seconds, with continued incoming readings, no active original panel, and no firmware/network maintenance. For an overtemperature fault, the restart limit is 5°C below the triggering threshold (215°C after a 220°C trip threshold). Other temperature/calculation faults require BT ≤235°C. Interrupted readings reset the wait; additional faults cannot loosen an existing lower recovery limit.

Once recovered, an explicit positive Heat adjustment or automatic Start on the screen/web clears the fault as part of that accepted command. Invalid settings, merely editing a target, polling, and external HiBean/Artisan commands do not clear it. PREHEAT still requires recording/cooling to have finished. STOP or switching cooling off can clear a recovered fault while keeping heat off. Unresolved faults remain latched. A reboot always starts with heat and automatic control off.

## Advanced settings

Touchscreen: **Settings → Advanced PID / ADRC**. Choose the controller, then use the PID gains, ADRC, Preheat, or Limits / target tab. Tap a value for a number keypad; Apply & save commits it.

Web: **Control** tab. The settings are grouped into the same areas. **Apply & save settings** sends the complete form. If a screen or other browser adjustment occurred while editing, the stale form is rejected. Use **Reload current settings**, review, and apply again. Settings are shared between screen and web.

Finish the roast or calibration, then turn automatic control off before changing the algorithm or its configuration. Turning hold off turns heat off. Applying a target only changes the target; **Enable temperature hold** is a separate action. If a hold is already active, applying a target changes that running hold. General temperature hold is distinct from PREHEAT; the CHARGE-to-manual behavior applies to PREHEAT.

| Controller | Implementation | Settings |
|---|---|---|
| Cubean PID | Existing conditional-integration PID with derivative on measured temperature | Kp, Ki, Kd |
| PID_v1 standard | Brett Beauregard's actual Arduino PID Library 1.2.1, ported to ESP-IDF; proportional on error, derivative on measurement | Kp, Ki, Kd |
| LADRC experimental | Original first-order linear ADRC implementation with an extended-state observer | Process gain b0, control bandwidth, observer bandwidth |

The algorithms share the heater ceiling, heater rate limit, and sensor/fault checks. The ADRC observer uses the actual limited heater output. PID gains are shared by the two PID choices; switching algorithms does not translate or retune them. ADRC does not use those gains. None is a thermally validated preset for this roaster. Existing saved gains and limits are retained on upgrade.

| Setting | Allowed range | Initial value |
|---|---|---|
| Kp / Ki / Kd | 0–100 each | Existing 12 / 1.5 / 5, or saved values |
| Heater ceiling | 1–100% | 70%, or saved value |
| Heater rate limit | 1–100 percentage points/second | 10, or saved value |
| Control interval | 500–2000 ms, whole numbers | 1000 ms |
| ADRC b0 | 0 (unconfigured), or 0.0001–10 °C/s per heater percentage point | 0; ADRC cannot start |
| Control bandwidth | 0.001–0.1 rad/s | 0.03 |
| Observer bandwidth | At least control bandwidth, at most 0.5 rad/s; bandwidth × interval in seconds ≤0.5 | 0.15 |
| Minimum preheat fan | 10–100%, whole numbers | 30% |
| Ready band | ±0.5–5°C | ±2°C |
| Ready dwell | 5–120 seconds | 15 seconds |
| Preheat time limit | 5–60 minutes | 30 minutes |

For a first-order approximation, b0 = K/T: K is the settled temperature change divided by the change in heater percentage points, and T is the response time constant in seconds. Roast Assist now estimates K and tau from a separately started supervised empty-drum test, when the data supports the fit. It waits for you to confirm the supervised verification; b0 is not retuned by merely selecting ADRC. Lamp radiation, airflow, probe position and beans can change the effective response. The simulated test's b0=0.03 is for its artificial plant and is not a recommended roaster setting.

Controller configuration, preheat target and existing Wi-Fi/settings survive a normal restart or OTA update. Active preheat and heat output do not resume after boot. Manual BT confirmation is no longer required. The web page never replays a start or unfinished edit on reconnect. Screen + web remain available together, and a disconnected laptop does not cancel standalone preheat or a roast.

## Autotuning with beans

This release supports passive loaded-roast identification and separate conservative PID/ADRC proposals through the companion. It does not run a relay autotuner with beans. A relay autotuner deliberately switches heat to provoke temperature oscillations and infer gains around one operating point. During a roast, moisture loss, changing bean properties and airflow can move that operating point. A result at one temperature/load would need verification elsewhere in the roast. Treat any future loaded autotune run as a supervised sacrificial batch; it should not be the normal production roast.

For the current comparison, keep batch mass, fan, preheat condition and probe configuration consistent. Record the chosen controller, gains, heater ceiling, rate limit and target, then compare time to target, overshoot, heater movement and response to the same small disturbance. Start with a supervised empty-roaster response check, then validate separately under the intended load. Empty-roaster tuning does not establish loaded-roast tuning. With your 150 g batches, keep that mass consistent when comparing loaded behavior. Manual CHARGE handoff is retained so preheat testing does not automatically become an automatic roast.

## Implementation references

- [PID_v1 upstream source and MIT notice](https://github.com/br3ttb/Arduino-PID-Library). Vendored sources, exact upstream blob IDs and port notes are under `main/vendor/pid_v1`.
- [ADRC first-order model and actuator limiting](https://pyadrc.readthedocs.io/en/latest/introduction.html). Conceptual reference; this firmware does not embed the Python library or claim equivalent validation.
- [Brett Beauregard's PID autotune project](https://github.com/br3ttb/Arduino-PID-AutoTune-Library). Not included or invoked by this firmware.

Build, Core/transport/settings tests, thermal simulations and browser/LVGL tests are documented in VALIDATION.md. No physical roaster was heated or board flashed during development. Sensor accuracy, actual thermal response, radio behavior and physical OTA reboot still require device testing.

See ROAST_ASSIST_GUIDE.md for bounded profile following, separately confirmed empty-drum verification, separate Save, preset rollback and loaded-model proposals.
