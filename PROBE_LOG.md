# Cubean S31 · PT100 comparison

**VIEWE PLCM-UES31S043H800V480C-U only.** Development firmware 0.11.4-pt2. See START_HERE.md for the air fryer wizard. The logger listens to the existing stock NTC packets and reads one extra MAX31865 locally. It never selects a controller, alters the decoder, changes a setting in the roaster or requests an output. The original controller and its ordinary communication continue to operate independently.

[Wiring and printable worksheets](Cubean_S31_PT100_Wiring.pdf) · [Offline viewer](Probe_Review.html) · [Verification](VALIDATION.md)

## Before connecting

- Resolve any restarting, brownout or unstable power first. Keep heat off. This release has no confirmed fix for earlier CPU lockups. Save your restart report first.
- Let the machine cool. Power off and disconnect the screen and roaster before touching wiring. Verify your board revision, pin 1, the breakout input voltage, jumper configuration and 430 Ω reference. Leave both CN3 CAN and RS485 terminals physically disconnected. H1 shares both TX lines with their transceivers.
- The MAX31865 takes the **PT100 only**. The stock NTC stays on the original roaster input. Keep the existing H1 pins 8/10 and signal ground for Cubean. Do not wire a passive NTC to the serial pins or in parallel with another meter.
- Mount the reference securely. Keep the leads clear of moving parts and heat. Avoid exposed live equipment and keep all electronics and connections dry. Never run the roaster with its stock probe removed or bypassed.
- Leave CS high between transfers. Check for a pull-up on the module per its schematic. The firmware enables its pins only after local confirmation and returns them to the GPIO reset state on exit.

## Wiring

| VIEWE H1 | Signal at S31 | Breakout label |
| --- | --- | --- |
| 1 | 3V3 | 3.3 V compatible supply input, VIN on the Adafruit board |
| 5 or 6 | Ground | GND |
| 11 | GPIO35, also RS485 TX | CS |
| 13 | GPIO53, also CAN TX | SDI or MOSI |
| 15 | GPIO55 | SCK or CLK |
| 16 | GPIO56 | SDO or MISO |

DRDY stays open. Use 3.3 V logic. Adafruit 3Vo is a regulator output. One matched pair of PT100 leads goes to F+ and RTD+. The other pair goes to RTD− and F−. Use the actual terminal labels and four-wire jumper arrangement for your module. The physical jumpers must agree with the software. Software SPI uses mode 3. GPIO36/54 are untouched.

## Cold first check

1. Update only a stable Full installation through its usual Update tab with the included 0.11.4-pt2 OTA image. Wait for **0.11.4-pt2-viewe-full** and refresh the page. Keep all outputs off. [Installation and recovery](START_HERE.md).
2. Start with a cool controller. In Standalone, open **Settings → Diagnostics → Probe log**. Defaults are 4-wire, 430 Ω and 60 Hz. The three selectors change only the next run. The values return to defaults at reboot. Use 50 Hz where appropriate.
3. Verify physical disconnection of both CN3 buses. Tap **Confirm CN3 disconnected** and **Start log**. With the independently powered screen alone you can already check the PT100, typically about 109.7 Ω at 25 °C. Expect no NTC packet with the roaster off.
4. For a paired check, use the normally connected stock NTC and a working, idle roaster telemetry link. Inspect **Diagnostics → RX packets** if needed. Let both probes settle together in a uniform environment. Compare 30 or more fresh pairs. A cold check verifies connectivity. It cannot establish high-temperature accuracy.
5. Tap **Stop log**. Wait for **Saved to SD** or download the CSV via the **Probe log** tab on the screen's usual dashboard. A working card mounted at the start gets a new file in its root, named probe_BOOT_RUN.csv. The SD journal is flushed each row and synced every five rows and on close. A reset can still lose the last rows or the file.
6. Save the full CSV before starting another log, updating or rebooting. **Replace log** reuses RAM for the new run and leaves existing SD files alone. If the SD card fails, the partial disk file may be incomplete. Use the browser copy while the screen still has the session. No automatic restart or resume.

Logging is for an idle bench comparison. Starting a roast, heat, airflow, drum, cooling, PID or maintenance ends the measurement task when it observes the change. The logger does not interlock other controls. Keep other operators and automation from changing outputs during the check. Never rely on a browser connection as a safety device.

![Simulated touchscreen](docs/v0110/screen44.png)

## Two ways to review

- On the local dashboard, use **Probe log** for the latest two minutes or the full run. The page reads a maximum of 24 samples at once. If the screen disconnects, browser data may be incomplete. Keep the device on a trusted local network. The existing dashboard has no separate read token.
- After shutdown, copy the SD CSV and open **Probe_Review.html** from the extracted folder in a desktop browser. Select the original full CSV. **Try simulated run** loads a labeled example generated by the firmware tests. The viewer runs locally without network access. It checks sequence, packet checksum, byte extraction and the temperature difference. It rejects edited, malformed or partial rows. Retain the original file and work on a copy if the final row was interrupted.
- **Steady points CSV** summarizes consecutive groups of 30 samples without reuse. Each group must have valid pairs, at most a 0.30 °C span on each channel, unchanged selected family and next requested range, and no interval longer than 1.5 seconds. This is a screening rule. A steady reading alone cannot establish a shared physical temperature. The full CSV preserves individual samples for analysis.

![Simulated dashboard](docs/v0110/web1230.png)

## New in v0.11.1 · Packet detail on SD

With a writable SD card, the logger attempts to save two files with the same boot and run identifiers. Stop the log and wait for it to finish. Shut down before removing the card. Save both originals.

| File | What it records |
| --- | --- |
| `probe_BOOT_RUN.csv` | The same 27 columns as before, including the PT100 and the nearest eligible stock packet at roughly one-second intervals. Use this file in the offline viewer. |
| `range_BOOT_RUN.csv` | A separate SD-only trace of checksum-valid stock packets, including those between PT100 samples. Join it to the paired file by `rx_seq` within a run. |

In both files `atom_family` is the curve selected for the packet. The range trace adds `confirmed_family`, the range after the two-frame confirmation rule. Those fields can differ briefly. The next request is a command choice and cannot establish the actual divider position. `atom_curve_C` is the unadjusted curve value. `transfer_C` is the temporary adjustment before rate limiting and smoothing. A row with `guarded=1` holds the prior filtered reading for an anomalous downward sample. Check `ntc_C` for the temperature used by the controller.

The trace uses a 24-frame queue. Check `queue_drops` for cumulative lost entries and check for skips in `rx_seq`. A slow or missing card, a naming collision, a write error or an interrupted run can leave the trace incomplete or absent. The main log's save indicator covers the paired file only. The live web download and RAM fallback contain the paired file only. Use Calibration history to access saved SD traces. The SD trace adds no extra PT100 conversions and the reference never feeds the decoder.

## What goes into the paired CSV

The screen targets one sample per second for up to 14,400 rows. It keeps one run in PSRAM. The logger snapshots packets at the PT100 conversion trigger and after conversion. Of those candidates it prefers the nearest unused packet that is at most 500 ms old at readout. Reception time is when the firmware processes the serial bytes. The roaster's internal sampling delay is unknown. A matched row does not guarantee simultaneous sensing.

| Columns | Interpretation |
| --- | --- |
| sample, elapsed_ms, boot_id, run | One-based row, elapsed milliseconds and session identity. Times are monotonic, with no wall clock required. |
| pt_sample_ms, pt_read_ms, rx_ms, rx_age_ms, rx_minus_pt_ms | Approximate PT100 one-shot trigger, read completion, packet reception, packet age at readout and signed reception offset from the trigger. A negative offset means RX came first. |
| rx_seq, packet_hex, ntc_raw | Checksum-valid sequence and exact 11-byte FE EF frame. Byte 3 × 256 + byte 4, counting FE as byte 1. The CSV samples frames at the PT100 rate. Sequence gaps between rows are expected. |
| atom_family, next_request | Selected Atom S3 Lite family and the next high/low range request. Their switching rules differ. Neither field proves the divider position inside the roaster. |
| atom_curve_C, ntc_C | Selected curve before smoothing and the actual filtered BT reported by the controller, in °C. The v0.11.1 decoder applies the range transition adjustment independently of logging. |
| pt_counts, pt_ohm, pt100_C | MAX31865 15-bit reading, resistance calculated as counts × RREF / 32768, and nominal IEC 60751 Pt100 temperature. Software range is −50 to 300 °C. The hardware and probe ratings still apply. |
| ntc_minus_pt100_C | Filtered NTC minus PT100. Positive means the S31 reads higher. Missing comparisons are blank. |
| ntc_status, pt_status, fault_hex | Require both status fields to be ok. Stale frames may retain the prior raw packet for diagnostics. Never use those rows for a fit. |
| steady_30, wires, rref_ohm, filter_Hz | A 1 means the trailing 30 samples meet the stability rule. The other fields record acquisition settings. |

## If a reading is missing

| Status | What to check |
| --- | --- |
| no_packet, stale | Verify the normal idle telemetry link. A disconnected NTC or unpowered roaster cannot produce paired records. |
| rejected | Inspect the stock sensor and controller diagnostics. Treat any controller fault separately and leave heat off. |
| check_spi | Power down. Check common ground, supply, CS, clock and the SDI/SDO directions. |
| rtd_fault | Record fault_hex. Check the matched leads, jumpers and module instructions with power removed. See the MAX31865 fault register table. |
| out_of_range, slow_read | The resistance is beyond the accepted range or a read took more than 350 ms. Exclude it from comparisons. |
| RAM only, SD failed | Download from the dashboard before reboot or a new run. Check the card only after shutdown. |

For decoder fitting, keep warming and cooling observations separate. Look for differences near the actual range transition and near the proposed 125 °C boundary. Compare the unfiltered curve against stable PT100 readings and verify on a second run. The logger applies no correction. A detachable NTC tested with an ohmmeter gives a separate resistance curve. It cannot produce protocol data by itself.

## Device references

- [VIEWE H1 connector and parallel transceivers](https://github.com/VIEWESMART/PLCM-UES31S043H800V480C-U)
- [Analog Devices MAX31865 register and timing specification](https://www.analog.com/media/en/technical-documentation/data-sheets/max31865.pdf)
- [Adafruit breakout pin labels](https://learn.adafruit.com/adafruit-max31865-rtd-pt100-amplifier/pinouts) and [wire jumpers](https://learn.adafruit.com/adafruit-max31865-rtd-pt100-amplifier/rtd-wiring-config)
- [Fluke resistance checks](https://www.fluke.com/en-us/learn/blog/digital-multimeters/how-to-measure-resistance) and [dry-block comparison](https://www.fluke.com/en-us/learn/blog/temperature-calibration/selecting-a-dry-well-dry-block-temperature-calibrator)
