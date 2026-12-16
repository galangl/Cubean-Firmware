# VIEWE desktop display test

Run from the project root after the IDF dependency fetch. Use a host compiler with assertions enabled.

```sh
cmake -S tests/ui_preview -B build-preview -DLVGL_DIR="$PWD/managed_components/lvgl__lvgl"
cmake --build build-preview --target preview
build-preview/preview 3 23 0
build-preview/preview 3 23 180
```

Arguments are theme (0–3), page and boot orientation (0 or 180). Page 23 exercises the angle controls with pointer input and verifies pixel output. Page 24 shows the confirmation preview for the opposite angle. Page 1 runs a roast/cooling simulation; 8 checks the idle character; 12 tests the preheat keypad. For the 0.9.2 calibration suite, run each of pages 1, 18, 19, 21, 22, 23, 25, 26, 27, 28 and 29 with every theme and both orientations. Pages 18/19 show Roast Assist and the plan editor. Pages 21/22 show review and heat input. Page 25 starts the supervised settling phase, 26 reviews a synthetic candidate, 27 inspects multiple failed checks with verification disabled, 28 confirms and then cancels verification, and 29 exercises invalid and valid plan edges through the keypad. These are UI fixtures, not measurements from a roaster.

Each invocation writes screen.ppm to its working directory. The renderer uses the shipping UI, RGB888 mapping and settings helper; simulated data, panel buffers, NVS and FreeRTOS stubs replace hardware.

For Full 0.9.3, also run 30 (Agtron graph with a deliberate gap), 31 (meter detail), and 32 (cold connection workflow) with all four themes and both orientations. The fixture simulates the meter; the separate test_meter_link.py drives the real client with stub Bluetooth services.

For 0.10.0, page 42 shows the active ARC panel with synthetic temperatures and a simulated hybrid trim. Run it across all four themes at 0 and 180 degrees. The companion model fixtures use a separate synthetic plant and different temperature ranges.
