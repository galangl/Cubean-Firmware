#!/usr/bin/env python3
"""Install Cubean VIEWE S31 Full over USB-C (CH340C). Requires esptool 5.7.0."""
import argparse
import pathlib
import subprocess
import sys

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="CH340C serial port, e.g. COM7 or /dev/ttyUSB0")
    args = parser.parse_args()
    image = pathlib.Path(__file__).resolve().parent / "firmware" / "Cubean_VIEWE_S31_Full_v0.11.5-bt1_full.bin"
    if not image.is_file():
        parser.error("Included full image is missing. Extract the complete ZIP first.")
    subprocess.run([sys.executable, "-m", "esptool", "--chip", "esp32s31",
                    "--port", args.port, "--baud", "460800", "--before", "default-reset",
                    "--after", "hard-reset", "--no-stub", "write-flash",
                    "--flash-mode", "dio", "--flash-freq", "80m", "--flash-size", "16MB",
                    "0x0", str(image)], check=True)

if __name__ == "__main__":
    main()
