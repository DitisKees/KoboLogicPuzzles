"""Single source of truth for pinned upstream firmware and simulator revisions."""
import json
import re
from pathlib import Path

HERE = Path(__file__).resolve().parent
LOCK = HERE / "upstream.json"

def load_pins(path=LOCK):
    pins = json.loads(path.read_text(encoding="utf-8"))
    if set(pins) != {"crosspoint", "simulator"}:
        raise ValueError("Invalid upstream lock keys")
    if set(pins["crosspoint"]) != {"release", "commit"} or set(pins["simulator"]) != {"commit"}:
        raise ValueError("Invalid upstream lock fields")
    if not re.fullmatch(r"[a-zA-Z0-9._+-]{1,80}", pins["crosspoint"]["release"]):
        raise ValueError("Invalid release tag")
    for name in pins:
        if not re.fullmatch(r"[0-9a-f]{40}", pins[name]["commit"]):
            raise ValueError(f"{name} must be pinned to a full commit SHA")
    return pins

if __name__ == "__main__":
    pins = load_pins()
    for name in ("crosspoint", "simulator"):
        print(f"{name}={pins[name]['commit']}")
