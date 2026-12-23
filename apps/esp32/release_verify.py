"""Validate the exact published A4 binary before explicitly advancing OTA."""
import argparse
import hashlib
from pathlib import Path
import re

CAPACITY = 0x640000
BOARD_TAG = b"CROSSPOINT-BOARD-V1:eego_a4;"
MANIFEST_NAME = "manifest-eego_a4.txt"


def version_tuple(version):
    if not re.fullmatch(r"(?:0|[1-9][0-9]{0,3})(?:\.(?:0|[1-9][0-9]{0,3})){2}", version):
        raise ValueError("Invalid firmware version")
    return tuple(map(int, version.split(".")))


def parse_manifest(raw):
    if not 0 < len(raw) <= 256:
        raise ValueError("Invalid manifest size")
    # Match the firmware's strict five-line ASCII manifest.
    lines = raw.decode("ascii").split("\n")
    if len(lines) != 6 or lines[-1] or lines[0] != "KLP-ESP32-1" or lines[2] != "eego_a4":
        raise ValueError("Invalid A4 manifest")
    version = version_tuple(lines[1])
    if not re.fullmatch(r"[1-9][0-9]{0,6}", lines[3]) or int(lines[3]) > CAPACITY:
        raise ValueError("Invalid firmware length")
    if not re.fullmatch(r"[a-f0-9]{64}", lines[4]):
        raise ValueError("Invalid firmware digest")
    return version, int(lines[3]), lines[4]


def verify_candidate(directory, expected_version, current=None):
    raw = (directory / MANIFEST_NAME).read_bytes()
    version, size, digest = parse_manifest(raw)
    if version != version_tuple(expected_version):
        raise ValueError("Release tag and manifest versions differ")
    firmware = directory / f"kobologicpuzzles-{expected_version}-eego_a4.bin"
    if firmware.stat().st_size != size:
        raise ValueError("Firmware length does not match manifest")
    data = firmware.read_bytes()
    if BOARD_TAG not in data:
        raise ValueError("Missing EEGOREAD A4 board tag")
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Firmware SHA-256 does not match manifest")
    if current is not None:
        previous = current.read_bytes()
        previous_version, _, _ = parse_manifest(previous)
        if previous == raw:
            return False  # Already active; do not delete/reupload the manifest.
        if version <= previous_version:
            raise ValueError("OTA version must increase; active release is immutable")
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--current", type=Path)
    args = parser.parse_args()
    version_tuple(args.version)
    if args.candidate is not None:
        print("advance" if verify_candidate(args.candidate, args.version, args.current) else "unchanged")
    elif args.current is not None:
        parser.error("--current requires --candidate")


if __name__ == "__main__":
    main()
