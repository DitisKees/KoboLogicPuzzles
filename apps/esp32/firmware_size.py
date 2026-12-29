"""Report actual A4 firmware image size against the OTA slot budget."""
import argparse
import json
import os
from pathlib import Path

from release_verify import CAPACITY

HERE = Path(__file__).resolve().parent


def report(size):
    # Compare exact integer byte counts, never rounded display percentages.
    if size <= 0 or size > CAPACITY:
        status = "error"
    elif size * 100 >= CAPACITY * 95:
        status = "critical"
    elif size * 100 >= CAPACITY * 90:
        status = "warning"
    else:
        status = "ok"
    return {
        "image_bytes": size,
        "capacity_bytes": CAPACITY,
        "remaining_bytes": CAPACITY - size,
        "used_percent": round(size * 100 / CAPACITY, 4),
        "status": status,
    }


def markdown(data, version):
    status = {
        "ok": "Below 90%",
        "warning": "Warning: at least 90% used",
        "critical": "Critical headroom warning: at least 95% used",
        "error": "Invalid image size / exceeds OTA slot",
    }
    return (
        f"## A4 firmware size ({version})\n\n"
        "| Metric | Value |\n| --- | ---: |\n"
        f"| Actual firmware.bin | {data['image_bytes']:,} bytes |\n"
        f"| OTA slot | {data['capacity_bytes']:,} bytes |\n"
        f"| Remaining | {data['remaining_bytes']:,} bytes |\n"
        f"| Used | {data['used_percent']:.2f}% |\n\n"
        f"**{status[data['status']]}**\n\n"
        "The separate `esp32-size-report` artifact contains the byte counts, "
        "linker map and per-library/per-file size reports. These linker reports "
        "also include static RAM; the OTA budget uses the exact binary size.\n"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    version = (HERE / "VERSION").read_text().strip()
    data = report(args.firmware.stat().st_size)
    data["version"] = version
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "size.json").write_text(json.dumps(data, indent=2) + "\n")
    summary = markdown(data, version)
    (args.output / "summary.md").write_text(summary)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as file:
            file.write(summary + "\n")
    print(summary)
    if data["status"] in ("warning", "critical"):
        print(f"::warning title=A4 firmware size ({data['status']})::"
              f"{data['used_percent']:.2f}% of the OTA slot used; "
              f"{data['remaining_bytes']:,} bytes remaining.")
    elif data["status"] == "error":
        raise SystemExit("::error title=A4 firmware size::Image is empty or exceeds the OTA slot.")


if __name__ == "__main__":
    main()
