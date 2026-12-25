# sTune6 on the VIEWE S31 Full

This test build pairs firmware 0.11.17-stune6-viewe-full with Cubean Connect for Windows 0.4.9. The CI image is unpaired. Keep any privately provisioned OTA private.

## Supervised empty-drum calibration

1. Before another test or reboot, use **Export test data** in the dashboard's **Roast Assist** section to keep the previous trace.
2. Use **Roast Assist → Calibration → sTune PI (test)** on the S31 or the calibration form on its refreshed web dashboard. Review the plan, including the stated review time, with the drum empty. Stay with the machine throughout. The default heat step and fan are both 30%.
3. Watch for the amber review banner after the heat pulse, heater-off observation and model checks. Open it promptly. It displays the proposed settings and countdown. Opening the banner never starts heat. The S31 can also play a tone at entry and at one minute remaining with Cat Cafe sound enabled and recording inactive. Connect can sound the system bell once per run and displays the time remaining at the last reading.
4. To request the heated hold, read the settings and use **Drum empty - Verify now** on the touchscreen. On the dashboard, check the empty-drum and supervision confirmation and press **Start supervised verification**. Use one interface. The controller checks the current temperature and the forecast again. A colder drum can fail the forecast while time remains.
5. Only after the hold passes and cooling completes, use **Save verified settings** on the S31 or **Save verified candidate** on the dashboard to apply the result. Check that storage succeeded. The result applies to the tested empty-drum conditions.
6. If review expires, the heater stays off, the controller requests cooling, and the unverified proposal cannot be saved or resumed. Export the result before restarting. Check any other reported failures separately.

## Time and protocol

- Selecting sTune on a default plan shows a 4,800-second total ceiling and up to 900 seconds for review. The existing hard maximum, 4,801-sample capacity, heat and temperature limits remain unchanged.
- The total must cover 300 seconds to settle, the selected step, 1,200 seconds observing decay, 90 seconds computing, the review period, 420 seconds verifying and 1,200 seconds cooling. The standard 600-second step with extended review requires at least 4,710 seconds. The editors use 300 seconds for review if the extended plan does not fit.
- The controller accepts an explicit reviewSeconds of 300 on compatible older plans. Only sTune can request 900. Missing, fractional, intermediate and underbudget requests are rejected. All non-sTune methods retain the five-minute review.
- The countdown reserves the full verification and cooling allowance. The request must arrive before the deadline. The run, control state, fresh telemetry, temperature, airflow and forecast are checked by the controller. Confirmation, saving and restarting remain separate actions.
- The compact and detailed status include calibrationPlan.reviewSeconds. An sTune review timeout without another failed check sets identification.reviewExpired. The previous numeric timeout detail is retained. The new advisory in Connect uses read-only status.

## Offline coverage

The host tests cover explicit confirmation after five minutes, rejection at the precise deadline even before the next control tick, a colder-start forecast veto, unchanged interlocks, and separate save and rollback. The dashboard tests check the countdown, mobile navigation and invalidation of old confirmations. Physical hardware, sound, Windows notifications and operator response still need a supervised bench test.
