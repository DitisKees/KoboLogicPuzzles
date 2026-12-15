"""Build the A4 OTA and first-install packages from PlatformIO outputs."""
from pathlib import Path
import argparse
import hashlib
import shutil
import zipfile

HERE = Path(__file__).resolve().parent
ENV = "eego_a4-gh_release"
CAPACITY = 0x640000

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--boot-app", type=Path, required=True)
    args = parser.parse_args()
    version = (HERE / "VERSION").read_text().strip()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    build = args.checkout / ".pio/build" / ENV
    firmware = build / "firmware.bin"
    data = firmware.read_bytes()
    if not 0 < len(data) <= CAPACITY:
        raise SystemExit(f"Firmware is {len(data)} bytes; maximum {CAPACITY}")
    if b"CROSSPOINT-BOARD-V1:eego_a4;" not in data:
        raise SystemExit("Missing EEGOREAD A4 board tag")
    name = f"kobologicpuzzles-{version}-eego_a4.bin"
    shutil.copyfile(firmware, out / name)
    (out / "manifest-eego_a4.txt").write_text(
        f"KLP-ESP32-1\n{version}\neego_a4\n{len(data)}\n{hashlib.sha256(data).hexdigest()}\n")
    license_file = args.checkout / "dist/LICENSE"
    (out / "LICENSE").write_text(license_file.read_text() + "\n\nKoboLogicPuzzles extension\n" + (HERE.parent.parent / "LICENSE").read_text())
    with zipfile.ZipFile(out / f"kobologicpuzzles-{version}-eego_a4-usb.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for path, target in [(build/"bootloader.bin","bootloader.bin"),
                             (build/"partitions.bin","partitions.bin"),
                             (args.boot_app,"boot_app0.bin"),
                             (firmware,"firmware.bin"), (out/"LICENSE","LICENSE")]:
            z.write(path,target)
        z.writestr("FLASH.txt", "EEGOREAD A4 ONLY. Back up the SD card and stock firmware first.\n"
            "With device in ESP32-S3 serial bootloader mode, run (esptool v5):\n"
            "esptool --chip esp32s3 --port PORT write-flash 0x0 bootloader.bin "
            "0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin\n"
            "Do not use this package on other devices. Subsequent updates: Settings > Update.\n")
    print(f"Firmware: {len(data)} / {CAPACITY} bytes")

if __name__ == "__main__":
    main()
