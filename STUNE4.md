# Cubean sTune4 and five-second bean chute

This development branch combines VIEWE S31 Full 0.11.10-stune4, Connect 0.4.3 and the GPIO5 ESP32-S3 chute. A valid touchscreen or web CHARGE queues one short-lived request. Connect uses the web path. A running roast timer alone cannot confirm physical movement.

## Public builds

* S31 uses ESP-IDF 6.1. Run `idf.py -DIDF_TARGET=esp32s31 build` from the repository root. The public OTA has an unpaired slot. Installing it disables automatic chute operation until privately paired.
* S3 uses Arduino-ESP32 3.x. Open `accessories/Chute/Chute.ino` for your ESP32-S3 board. Without the local private_key.inc the public build leaves the servo signal as an input and starts neither Wi-Fi nor ESP-NOW. This is an inactive build.
* See [Connect source update](connect/README.md) for Windows. Test from connect with `python -m pytest tests/test_firmware_compatibility.py tests/test_bridge.py` after installing the test dependencies.

## Private installations

Keep your existing paired builds for operation. The local S3 include supplies the 16-byte key array and CHUTE_AP_PASSWORD macro. The S31 slot must be provisioned offline with the same unique radio key. Never commit private includes, paired binaries, passwords or build directories. No shared fallback credentials are supplied.

The paired chute commands 500 microseconds for five seconds, then 1000 microseconds to close. Verify mechanical travel and closure with the machine cold and empty under direct supervision. Signal telemetry cannot verify door position.
