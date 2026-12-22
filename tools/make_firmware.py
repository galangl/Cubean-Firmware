#!/usr/bin/env python3
"""Package a VIEWE Full IDF build. Run in an activated ESP-IDF shell."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build", type=Path, default=root / "build")
args = parser.parse_args()
build = args.build.resolve()
out = root / "firmware"
out.mkdir(exist_ok=True)
prefix = "Cubean_VIEWE_S31_Full_v0.11.4-pt1"
flash = json.loads((build / "flasher_args.json").read_text())
application = build / flash["app"]["file"]
data = application.read_bytes()
assert data[0] == 0xe9 and int.from_bytes(data[12:14], "little") == 32
assert data[80:112].split(b"\0", 1)[0] == b"cubean_viewe_full"
assert data[48:80].split(b"\0", 1)[0] == b"0.11.4-pt1-viewe-full"
assert len(data) <= 0x600000
full = out / f"{prefix}_full.bin"
command = [sys.executable, "-m", "esptool", "--chip", "esp32s31", "merge-bin", "--output", str(full)]
command.extend(flash["write_flash_args"])
for address, filename in flash["flash_files"].items():
    command.extend([address, str(build / filename)])
subprocess.run(command, check=True)
merged = full.read_bytes()
for address, filename in flash["flash_files"].items():
    expected = (build / filename).read_bytes()
    offset = int(address, 16)
    assert merged[offset:offset+len(expected)] == expected, filename
ota = out / f"{prefix}_ota.bin"
shutil.copyfile(application, ota)
(out / "SHA256SUMS.txt").write_text("".join(
    f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in (full, ota)
))
print(f"Verified merged regions. Full: {full.stat().st_size} bytes; OTA: {ota.stat().st_size} bytes")
