# First crack assist · VIEWE S31 Full · 0.11.3

This is an optional listening aid for the VIEWE PLCM-UES31S043H800V480C-U. Detection alone does not mark a milestone, choose a profile, alter outputs, start development timing, or unload beans. Use your own judgment. A pop can be missed; a mechanical rattle can mimic several beans.

## Cracked-bean prompt

Version 0.11.3 adds a persistent cracked-bean popup to the touchscreen and the Wi-Fi dashboard. It says **First crack detected?** and **Tap FC START to mark it and start development timing.** Tap **Mark FC START** if you agree, or **Dismiss** to clear this cluster and let the detector listen again. Confirmation uses the tap time, not the earlier suggested time. A response on either interface clears the prompt on both. The screen shows it on any page; the browser keeps it visible while scrolling. STOP + COOL stays accessible.

The popup uses the existing standard detector's candidate alert. The detection thresholds, score and recording behavior are unchanged. A partial score or isolated pop does not trigger it. Mark FC manually whenever you hear it, even without a prompt. Enable crack assist again after a restart.

## Reading the FC bar

On the VIEWE, turn on **Settings → Sound → Crack assist** after each restart. Refresh the Wi-Fi dashboard after updating. The new bar appears under the graph during a roast. It does not need a recording. The dashboard and touchscreen use the same live score.

**85%** means the detector has several pieces of evidence for first crack. It is not an 85% probability, a fraction of roast time, or an instruction to change heat. The number can go back down.

- Bean temperature (BT) and rate of rise (RoR) relative to your past marks can contribute up to 40%. The early reading stays at zero before 2:00 or below 140°C. An inactive or stale reading is not evidence.
- From 2:00 and a fresh BT of at least 170°C, the microphone can add evidence once the noise floor settles. One accepted pop can bring the score up to 70%; two can bring it up to 90%. Isolated sounds fade out within ten seconds.
- **100%** means the standard detector has a cluster for you to check, or you marked FC. Only the detector's alert can sound the optional web chime. Press **FC START** when you actually hear it, even if there is no alert. The bar does not mark events or adjust the roaster.

**FC in ~0:45** means the current RoR would bring BT to the median of your matching past FC marks in about 45 seconds. This is a moving estimate. It is shown only within 35°C and four minutes of that temperature, rounded to five seconds. At the reference it changes to **At typical BT**. If the history is missing or too scattered, or RoR is outside 1–40°C/min, there is no countdown. Sound detection still works without a match.

For the best match, enter the same bean name and green weight, then mark **FC START** and **DROP**. The reference uses up to 100 completed controller roasts with valid FC marks. It matches names ignoring ASCII case and extra spaces and weights within 10% of the current batch. Unnamed beans only match unnamed beans; a missing weight only matches another missing weight. A single match is a rough guide. A spread over 8°C in the middle of the history suppresses the estimate. Native Cubean history on microSD supplies previous marks after reboot. Without a card, new marks last until restart. Background profiles and uploaded reference files do not become examples.

## If first crack is missed, early or late

1. Before **CHARGE**, with a working microSD card, choose **Settings → Sound → Roast audio → Record next roast**. This arms one roast and enables crack assist. Listening alone saves no audio. The mic can pick up nearby speech.
2. If you hear first crack, press **FC START** as usual. If the button was pressed late, note the time you heard the first sustained pops separately. Note any simultaneous fan adjustment, tap, bean-trier noise or rattle.
3. Let the recording finish saving. From the card, keep the same roast's original **.wav**, **_fc.csv**, and **.json** together. A screenshot of the full graph with its time axis can substitute for the JSON. Upload these together for review, with a short note such as “Heard it at 06:45, marked at 06:49, no alert.” A single ZIP is fine. Check the audio for private conversations before sharing.
4. If you have only a phone recording, include its timing relative to CHARGE. The sound can still be reviewed, but it cannot show exactly what the VIEWE microphone picked up. A chart alone cannot reconstruct the sound.

## First crack on the live Wi-Fi dashboard

This version includes the previous VIEWE Full features, recording and learning review. Use the matching application OTA file only. Once installed, refresh any open dashboard tabs so the page and device version match. The browser connects over the existing dashboard WebSocket, not through Cubean Connect. No new app, account or MCP setup is required.

1. On the VIEWE choose **Settings → Sound → Crack assist: ON**. It resets to off at reboot. Enabling the mic is a local decision. The web page does not need browser microphone access and receives no audio. Use the separate **Roast audio** option only if you want a recording.
2. On the browser's **Roast** tab, the small status beside the title shows whether the detector is armed, settling, listening or needs attention. Tap **FC chime: Off** to preview the rising two-note tone and turn it on in this tab. Enable it only in the tab/device where you want to hear it. Use the same button to turn it off. It starts off after a reload. Browser volume, sleep, tab suspension and audio permissions affect playback. Keep the page open and visible and continue listening yourself.
3. A possible cluster turns **FC start** amber and opens the cracked-bean prompt with **First crack detected?** and the instruction to tap FC START. The popup stays visible while you scroll or switch dashboard tabs, below the STOP + COOL header. **First pop** is the estimated beginning of the cluster; **Alert** is the detector decision. Both are roast elapsed times. The dashboard normally checks once per second. This is an in-page notice, not a background OS push notification.
4. If you agree, tap **Mark FC START**, the amber **FC start** button, or **FC START** on the VIEWE. The accepted command marks the controller's current roast time. For example, first pop 06:45, alert 06:50, and confirmation at 06:51 produce an FC event at 06:51. Mark manually even if no alert appears. **Dismiss** or **Settings → Sound → Dismiss and reset** on the screen clears the pending cluster everywhere and lets the detector settle and listen again.
5. Confirmation and dismissal are for the current alert only. If another client responds first or a control changes before your reply arrives, review the most recent device state. The client never retries a mark. A stale or disconnected page hides the alert and disables commands. Your learned model is still a separate comparison in the CSV, never the trigger for a live notification.

## Try it

1. Install only the matching **Full-layout VIEWE S31** application ending in `_ota.bin` using the normal standalone update process with the roaster idle, cool and all outputs off. Confirm version `0.11.3-viewe-full`. This build is not for Waveshare.
2. Open **Settings → Sound → Check mic (10 s)** in idle Standalone. Speak near the display and compare the peak reading with a few seconds of quiet. Check for a blocked microphone opening if it stays silent. Lower the ambient noise if it clips constantly. A speaker test does not verify the microphone.
3. Select **Crack assist: ON**. The setting lasts until switched off or the controller restarts. The speaker mute is independent. Crack assist alone saves no audio. See the separate one-roast option below. There is no PID calibration or separate empty-drum test for this.
4. Run a normal supervised roast and mark **CHARGE** on Cubean to start its recording. No automatic profile is necessary. On Roast or Details, **Armed** means waiting for both 2:00 elapsed and a fresh BT of at least 170°C (338°F). This is an eligibility threshold, not a prediction of first-crack temperature. The detector then learns the noise floor. Keep listening while it settles.
5. **Listening** changes to a transient count. **FC?**, an amber **FC START**, and the cracked-bean prompt indicate a possible cluster. The small time on the amber button is its first candidate pop. Tap **FC START** when you judge first crack has begun, even without a prompt. Cubean records the tap time, never the suggested time. The normal manual controls and STOP + COOL remain available.
6. If the alert is early, tap **Dismiss** in the prompt or use **Settings → Sound → Dismiss and reset** to listen again. Sound shows the candidate and cluster times until a reset or new session. Marking FC ends the on-screen prompts. Only when recording is on can the timing CSV log a later cluster for comparison. Compare your manual marker with the assist over several ordinary batches; manual markers do not train the detector.

## Save and teach one roast at a time

**What you see.** The standard detector opens the cracked-bean popup on any VIEWE page. On Roast or Details it also shows **FC?** and turns **FC START** amber. The time under it is the first candidate in a group. In the Cat Café touchscreen alert example, the clock is 10:00 and the suggestion is 09:54. Your tap at 10:00 marks 10:00. The screen itself is silent; the browser chime is optional. Detection never marks FC or changes outputs by itself. Dismiss an early suggestion in the popup or under Settings → Sound → Dismiss and reset. If you hear first crack before the prompt, mark it anyway.

**First recording.** Use the ordinary supervised roast workflow. No empty-drum, PID or separate auto-tune run is required. Keep the case and mic openings in their normal position. Allow at least 6 MB per minute on a working microSD plus 12 MiB reserve (for a 10-minute roast, start with at least 80 MB free).

1. With the controller idle, run **Settings → Sound → Check mic (10 s)**. The level should change in response to sound; the test itself is never saved. If it stays silent or constantly clips, fix that before collecting examples.
2. On the screen choose **Settings → Sound → Roast audio → Record next roast**. This arms one batch for up to 30 minutes, enables standard crack assist, and shows ARM in the INFO button. It is off by default and not saved across reboots. You can cancel there. Only arm when ready: a CHARGE accepted by this controller starts recording, including one from another supported control interface.
3. Mark **CHARGE on Cubean**. Check for REC. This saves the room sound, including voices. Cat cues and speaker tests pause during recording. Keep the roast supervised. Use a consistent manual reference: mark FC START when you recognize a series of pops, not an isolated early tick. That tap is a timing reference, not an individual audio label.
4. DROP ends recording. You may also use Stop recording on the audio page; it does not stop the roast. A stop, fault, cooling, new session, write failure or recording limit can end capture early. Wait for **Saved to SD** in Roast audio and allow the normal roast save to finish. If ERR appears, inspect the audio page. You can now use the Wi-Fi download page. For card access instead, after cooling, switch the device off before removing the card.
5. Open the Cubean Wi-Fi dashboard → **Roast Files → Roast recordings**. After recording and heating finish, choose **Download WAV**, then **Crack CSV** for the same row. **Roast JSON** is also available when the roast saved successfully. Existing FC2–FC4 recordings work too. Keep all filenames intact. Alternatively, after cooling and powering off, copy the matching pair directly from the card’s top level, e.g. **roast_12345678.wav** and **roast_12345678_fc.csv**. See [RECORDING_DOWNLOADS.md](RECORDING_DOWNLOADS.md).

**Teach it in your browser.** Open Cubean_FC_Review.html in a desktop browser. No server, account, audio upload or command line required.

1. Use **Open WAV + CSV** and select both matching files together. Load an earlier saved labels JSON if available. Compare the standard prompt with your tap. An alert that came after your mark is logged for review only. When recording, the standard detector can continue in the background after the manual marker; only its first successful cluster is kept in the CSV.
2. Try **Around FC** to hear isolated sounds near your reference, and **Earlier in roast** for controls. These are search shortcuts, not labels. Use Previous/Next or the waveform. Play the sound at the orange line, then use 0.6 seconds or half speed if several overlap. **Near touch** can reveal taps. If a waveform location is not an extracted candidate, you can listen but cannot label that point for this model.
3. Choose **Bean pop** for a clear isolated bean crack, **Drum / fan** for a rattle, click or motor sound or **Tap / other noise** for a knock or other false trigger. Choose **Unsure** for mixed, clipped or ambiguous clips. Include tricky examples; don't label everything after FC as a bean. Try for at least 8 clear beans and 8 distinct non-beans, across several roasts if needed. This is the export minimum, not an accuracy guarantee.
4. **Save labels** before closing. Save the newest combined JSON and reload it next time. It stores roast IDs, times, labels and seven sound measurements; it does not contain the recording. Labels only live in the tab unless you save. Keep the audio pair for review. Use **Save fc_model.txt** to write up to 64 examples per class. The two noise types are combined; unsure labels are excluded.
5. With the controller powered off, put the unmodified **fc_model.txt** at the card root. Remove browser suffixes like (1). Restart and check for **Your examples are loaded** in Roast audio. If the file is missing or malformed the usual detector still works. Remove the file and restart to disable the comparison.
6. Arm and record another batch. Standard detection still drives the visual prompt. Your example-based prediction is separate and goes to the CSV only. Compare both times with your mark on multiple new roasts. The reviewer also replays using the loaded labels from *other* roast IDs. A new training file must be exported and copied to the card for changes to reach the controller. No autonomous learning or PID changes occur.

## Technical notes

- WAV: 48 kHz, signed little-endian PCM16, mono left input, 5.76 MB/minute. The first fraction of a second is silent to discard older DMA audio. GAP rows flag padded intervals. Timing is approximate because input buffering, 4 ms blocks, touch latency and display refresh differ. The reviewer checks paired filenames, duration, WAV header and the completion row. An interrupted or incomplete file may need separate recovery.
- CSV: ms from CHARGE, sampled BT, heat, fan, drum, screen touch counter changes, manual mark, standard first/alert and optional MODEL_FIRST and MODEL_ALERT. Use the timestamps, not row order: end-of-run markers are appended. CANDIDATE rows are eligible for comparison; CONTEXT rows can be labeled but were outside the window or too close to a change. Eligibility requires 2 minutes, fresh BT at least 170°C, and a settling interval. It is not a target FC temperature.
- Each candidate has seven integer dB measurements: two bands relative to their background, high/mid balance, peak relative to combined band power, attack and two decay measures. The comparison sums the three nearest squared distances per class. It requires a close match with a margin over noise, then three irregularly spaced hits within 10 seconds spanning at least 350 ms. The comparison does not use your tap time to predict the cluster. No single example guarantees a match.
- This is deliberately a comparison build. The existing FC alert stays independent of labels. A repeated sound from the case may fool either detector. Validate with a different batch, then different fan settings or beans. Check missed and early alerts as well as the timing of successful detections.

## How it rejects roaster noise

The pinned VIEWE BSP 1.0.2 supplies a shared ES8389 with full-duplex I2S. The pinned esp_codec_dev 1.5.11 codec config defaults to ADCL plus DAC reference on the right. Use only the left input at 48 kHz, 16-bit. The existing low-priority audio worker owns both directions. Reads have a timeout and run outside the control mutex. Input is not consumed while inactive apart from in-flight frames. Only an explicitly armed CHARGE may start a recording.

The detector compares the power of each 4 ms frame in two broad frequency bands against a moving estimate of background power, then checks for a fast rise and decay. It merges nearby responses within 80 ms. It requires at least three distinct hits over at least 350 ms and at most 10 s, rejecting spacing that repeats at a steady period, including one missed beat. From 0:15 it also counts how often the machine knocks. The cluster must exceed what the preceding minute (excluding the latest ten seconds) would produce by chance, so a rattling drum raises the number of pops needed. The two-pop advisory is off when that minute contained two or more qualifying knocks. One does not count: it may be an early pop. Standard waits up to one more interval (two seconds at most) before trusting a pair, and starts that wait again after a tap, fan step or sound cue, because a drum beat may have gone unheard; Sensitive does not wait; Strict never uses pairs. These are practical heuristics, not unique acoustic signatures. Three irregular mechanical clicks, speech or a nearby second roaster can still cause an alert.

A screen touch masks about 0.6 seconds around the tap. Speaker playback, a gap exceeding 150 ms, changes in the drum or filter command, or a cumulative change of at least five fan percentage points pause detection for about two seconds while the background estimate settles. Pops heard before any of these still count until they are ten seconds old. Dismiss and False Alarm do clear them. Frequent fan adjustments can still hide real cracks. Missing BT, cooling, maintenance, an active calibration, or a fault prevent detection. The alert stays separate from the real FC event and development timer.

## Original detector replay (FC1, unchanged alert rules; not the trained comparator)

The replay compares the production detector with a fixed peak threshold of 9,000 PCM counts using the same temporal grouping. The baseline threshold was chosen from three tried on the development recordings. Neither detector was given the labeled crack times. Both started evaluating after the first 120 s. No BT, touch, or output command logs were available for these audio-only tests. Timing below refers to the algorithm's cluster decision, before the short UI guard. The data was also used for detector development. This is **not** an independent estimate of Cubean accuracy.

| Audio | Detector | Within labeled period | Early | Missed | Late | Median seconds into period, in-period alerts only |
|---|---|---:|---:|---:|---:|---:|
| Original | Adaptive | 19/21 | 2 | 0 | 0 | 13.1 |
| Original | Fixed level | 14/21 | 6 | 1 | 0 | 36.8 |
| Added synthetic noise | Adaptive | 20/21 | 1 | 0 | 0 | 17.2 |
| Added synthetic noise | Fixed level | 13/21 | 7 | 0 | 1 | 33.0 |

The two early original alerts were on the two Panama roast 2 microphone tracks (137.9 and 189.6 s, first labeled window beginning at 790 s). One Costa Rica track alerted 99.3 s into the positive interval. Early and late calls can be large. Labels describe 10 s windows, not precise pop timestamps. Multiple microphone tracks can capture the same roast. The 21 tracks should not be treated as 21 independent physical trials. Synthetic noise is a stress test, not a recording of a Cubean. The better count with extra noise can result from masking spurious clicks; it does not mean noise improves detection.

- Replay source: [syamaner/coffee-first-crack-audio](https://huggingface.co/datasets/syamaner/coffee-first-crack-audio/tree/7796073664df20903859eb8d6ba5a71ec05ec84e/data), Apache-2.0. Sort by recording and timestamp; downmix and resample to 48 kHz. No dataset audio included.
- Background: [Wilson, Coffee roasting acoustics](https://doi.org/10.1121/1.4874355), [ROEST first crack detection](https://www.roestcoffee.com/support/getting-started/first-crack-detection-v2), [VIEWE BSP audio](https://components.espressif.com/components/viewesmart/bsp_ues31s043h800v480c_u/versions/1.0.2/api). Filter settings and grouping are experimental Cubean settings.

## Reproducing the checks

Build from the root with the pinned ESP-IDF 6.1.1 commit `051e4c4eb20346e043cdd47bc388fde75ff8af63`, preview target esp32s31, and the supplied dependency lock.

```sh
idf.py --preview build
python tools/make_firmware.py --build build
python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.11.3_ota.bin
python tests/run_range_suite.py
g++ -O3 -std=c++17 -Wall -Wextra -Werror -I main tests/crack_replay.cpp -o build/host/crack_replay
# In a separate Python environment with numpy, scipy, soundfile and pyarrow:
python tests/crack_benchmark.py /path/to/four/parquet/shards build/host/crack_replay
```

## FC4 validation (previous build; current results are in VALIDATION.md)

- FC4 gauge: checked combinations of recent sounds, matched history, inconsistent or missing history, irregular timestamps, stale readings, manual marks and estimated time. Browser checks also covered no chime or alert for a partial score and hiding a stale score.

- Shipped HTML and layout script in Chromium against a simulated VIEWE socket: desktop and mobile, cross-tab confirm/dismiss, all four themes, sticky alert, disabled duplicate actions, tap time, recovery after a connection loss, one chime per alert per opted-in tab, and no command replay. Tests check Web Audio scheduling; device speakers were not listened to. Run with Playwright using node tests/fc_web_test.cjs. Set CHROMIUM_PATH if appropriate.
- Previous FC3 validation: production WebSocket handler and actual command logger exercised separately with host shims in tests/preheat_protocol_test.py and tests/hibean_link_test.py. Includes stale response, one journal row and no output change on confirm or dismissal. Dashboard regression tests covered layout customization, paired sliders, primary controls, preheat, OTA and reconnection.
- The existing FC2 waveform reviewer, recording workflow and audio replay results are included for context. They are not an accuracy test of the new score or its ETA.

- AddressSanitizer and UndefinedBehaviorSanitizer host suite: all 20 passed. Includes one-shot arming and expiration, stale sessions, microphone failure, queue saturation, fault, empty card budget, no replacement of files, mono channel, leading silence, injected gap, timing reference, late cluster after manual tap, bounded model parsing and distance rejection.
- LVGL simulator (FC4): all 56 cases passed across four themes, 0° and 180°, pages 1, 11, 47, 48, 49, 50 and 51 (roast, sound, standard alert, mic check, arming/cancel, recording stop and the live FC meter). Simulator guide: tests/ui_preview/README.md.
- Previous FC4 image: ESP32-S31, cubean_viewe_full, 3,315,632 bytes. SHA-256: 778e6b4c9603601d6a96dccdd1ed65d33a9ecf59eb506435d6496c7235f6b87f. The production uploader accepted the exact file and rejected simulated transfer, validation and flash failures. Flash calls were simulated.
- With Python Playwright and Chromium installed, run python tests/fc_review_browser.py after the host suite. This browser test generates a synthetic WAV and timing CSV through the writer, tests playback and labeling, reloads the model in C++ and compares the reported cluster with a browser replay on a synthetic repeat. This is a consistency check only.
- Wider review gate: compile tests/fc_candidates.cpp with g++ -std=c++17 -O3 -I main and use tests/fc_count.py with the converted PCM directory and the executable. Across 21 pre-existing public recordings the median number of candidates inside the annotated interval was 150. A time interval is not an individual crack label. Many are background events. These counts do not establish recall or precision.
- No physical microphone, speaker, SD throughput, hardware update, boot, radio coexistence or roast test performed on this build. Check mic and recording quality on the actual installed screen before relying on the recordings. Learning results are for review only.
