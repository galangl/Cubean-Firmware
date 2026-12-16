# Reproducing the 0.9.2 checks

Run from an extracted project root on a Linux host, using the ESP-IDF version in START_HERE.md. The browser tests use Node with Playwright and a Chromium executable. Use the browser tests in a separate checkout if preserving the supplied screenshots. These checks use simulations, not a connected board.

## Actual target

```sh
idf.py --preview build
python tools/make_firmware.py --build build
python -m esptool --chip esp32s31 image-info firmware/Cubean_VIEWE_S31_Full_v0.9.2_ota.bin
```

Run the host checks after fetching the pinned IDF components. The package supplies the build log excerpt (workspace paths normalized), complete image inspection, compiled files, and hashes. Rebuilding can change the application hash due to embedded build metadata.

## Linux host tests (Bash, GCC, assertions enabled)

```bash
set -e
checks=( -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie )
inc=managed_components/espressif__cjson/cJSON
mkdir -p build/host
gcc "${checks[@]}" -c "$inc/cJSON.c" -o build/host/cJSON.o
for item in thermal_test assist_protocol_test assist_test calibration_safety_test core_test shared_control_test fault_recovery_test preheat_test
do
  extra=()
  args=()
  if [[ "$item" == assist_protocol_test ]]; then
    extra=(build/host/cJSON.o)
  fi
  if [[ "$item" == calibration_safety_test ]]; then
    args=(tests/run3_samples.txt)
  fi
  g++ -std=c++17 "${checks[@]}" -I main -I "$inc" "tests/$item.cpp" main/vendor/pid_v1/PID_v1.cpp "${extra[@]}" -o "build/host/$item"
  ASAN_OPTIONS=detect_leaks=0 "build/host/$item" "${args[@]}"
done
python tests/control_settings_test.py
python tests/test_display_handoff.py
python tests/ota_handler_test.py firmware/Cubean_VIEWE_S31_Full_v0.9.2_ota.bin
```

The input fixture is run 3's five numeric columns. The replay findings saved here were obtained with the supplied handoff's original `diagnostics/analyze_calibration.py` using that folder's `Cubean_calibration.json` and a separate output directory. The fixture checks the new rejection path, not the old Python fit.

## Screen and browser

Follow tests/ui_preview/README.md, using the managed LVGL component, to build the preview and run the listed 88 cases. For the browser, set CHROMIUM_PATH to a Chromium executable accessible to the test user.

```sh
CHROMIUM_PATH=/tmp/chromium node tests/assist_web_test.cjs
CHROMIUM_PATH=/tmp/chromium CUBEAN_OTA_IMAGE=firmware/Cubean_VIEWE_S31_Full_v0.9.2_ota.bin node tests/ota_browser_test.cjs
```

All simulated inputs, screenshots and model estimates are examples, not settings to load into a roaster.
