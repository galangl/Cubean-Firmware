# Cubean VIEWE S31 Full 0.9.1 — December 12, 2026

For VIEWE PLCM-UES31S043H800V480C-U. These are build checks and host simulations. No physical screen or roaster was flashed, powered, or controlled. Real update/reboot, flash retention, GT911 alignment, LCD timing, animation speed and absence of tearing require a board check.

## Release images

ESP-IDF 6.1.1 release/v6.1 commit f055aa2808c74600d73215977dc53365f2b4010d, preview esp32s31, esptool 5.7.0. The application is **cubean_viewe_full**, version **0.9.1-viewe-full**, chip ID 32, 16 MB DIO. Image checksum and embedded validation hash passed. The OTA file is the 3,137,600-byte app, within the 6 MiB slot. The 3,268,672-byte full image contains the bootloader, partition table, OTA metadata and identical application at their build-defined offsets. See [image information](docs/v091/image-info.txt) and [checksums](firmware/SHA256SUMS.txt).

The 0.9.0 partition table, SDK settings, pinned dependencies, core, decoder, control algorithms, recording, network and web code are unchanged. No companion or roaster wiring changes are required.

## Orientation and interface

The default and fallback is Normal. The physical panel uses two RGB888 DMA buffers. In Normal, LVGL renders directly to them. Flipped mode uses an extra 1,152,000-byte logical canvas in PSRAM allocated on first use and retained until reset. Dirty tiles are rotated into the inactive buffer, including the prior frame's updates to keep alternating buffers synchronized. Both modes use the existing blocking S31 frame handoff. The GT911 data hook maps all contacts before gesture and pointer processing. The dedicated flip180 setting is written on Keep, outside the control mutex; previews and cancellations do not modify that setting.

- [Eight orientation runs](docs/v091/orientation_tests.txt): four themes × two startup orientations. The native LVGL harness verifies frame alternation, every rotated pixel against the logical image, five simultaneous coordinate pairs including corners, actual button hits, timeout with a finger down, Revert, blocked and interrupted previews, preservation of control status, failed storage writes, saved state readback and navigation. The NVS and display peripherals are simulated.
- [32 additional UI runs](docs/v091/native_ui.txt): roast, idle animation, preheat keypad and confirmation preview, in each theme and startup orientation. The roast test includes 12 simulated minutes, DROP, five minutes cooling and 50 cooling cycles, checking retained samples, elapsed time and events.
- [Display handoff](docs/v091/test_display_handoff.txt): the production semaphore block handles early and late completion, stale tokens and nonfinal flushes. [Settings regression](docs/v091/control_settings_test.txt): existing control settings round trip without restoring outputs under simulated NVS.
- Screens from the native renderer: [settings](docs/v091/display-options.png), [confirmation](docs/v091/preview-180.png), [flipped settings](docs/v091/display-flipped.png), [flipped roast](docs/v091/roast-flipped.png). The inverted screenshots represent the raw panel viewed before physically turning the housing.

## OTA simulation

The [production handler](docs/v091/ota_handler_test.txt) accepted the shipping image byte for byte using simulated flash and HTTP. Interrupted/corrupt uploads, incorrect targets, a STOP during upload and simulated flash errors did not select an invalid image. The [browser test](docs/v091/ota_browser_test.txt) sent the same image and required the expected version and image hash for success using a simulated endpoint. Hardware OTA remains unverified.

Run instructions: [build and installation](START_HERE.md) and [host display harness](tests/ui_preview/README.md). The docs/v090 folder is historical evidence for the prior release only.
