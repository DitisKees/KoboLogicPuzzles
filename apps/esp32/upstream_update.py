"""Propose a forward-only CrossPoint update; never merge or publish it."""
import argparse
import json
import os
import re
import urllib.parse
import urllib.request
from pathlib import Path
from upstream_pins import HERE, LOCK, load_pins

CROSSPOINT = "crosspoint-reader/crosspoint-reader"
SIMULATOR = "crosspoint-reader/crosspoint-simulator"

def api(path):
    req = urllib.request.Request("https://api.github.com/" + path, headers={
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
        "User-Agent": "KoboLogicPuzzles-upstream-monitor",
        **({"Authorization": "Bearer " + os.environ["GH_TOKEN"]} if os.environ.get("GH_TOKEN") else {}),
    })
    with urllib.request.urlopen(req, timeout=30) as reply:
        return json.load(reply)

def tag_commit(repo, tag, get=api):
    obj = get(f"repos/{repo}/git/ref/tags/{urllib.parse.quote(tag, safe='')}")["object"]
    # Annotated tags can point to other tags. Bound the dereferencing chain.
    for _ in range(5):
        if obj["type"] == "commit" and re.fullmatch(r"[a-f0-9]{40}", obj["sha"]):
            return obj["sha"]
        if obj["type"] != "tag":
            break
        obj = get(f"repos/{repo}/git/tags/{obj['sha']}")["object"]
    raise ValueError(f"{repo}: tag does not resolve to a commit")

def direction(repo, old, new, get):
    if old == new:
        return "identical"
    result = get(f"repos/{repo}/compare/{old}...{new}")
    status = result["status"]
    if status == "ahead" and result["merge_base_commit"]["sha"] == old:
        return status
    if status in {"behind", "identical"}:
        return status
    raise ValueError(f"{repo}: upstream histories diverged; review manually")

def propose(pins, get=api, tag=None):
    if tag:
        release = get(f"repos/{CROSSPOINT}/releases/tags/{urllib.parse.quote(tag, safe='')}")
    else:
        release = get(f"repos/{CROSSPOINT}/releases/latest")
    if release["draft"] or (release["prerelease"] and not tag):
        raise ValueError("Scheduled updates must use a stable published release")
    tag = release["tag_name"]
    if not re.fullmatch(r"[a-zA-Z0-9._+-]{1,80}", tag):
        raise ValueError("Unexpected release tag")
    candidate = tag_commit(CROSSPOINT, tag, get)
    if direction(CROSSPOINT, pins["crosspoint"]["commit"], candidate, get) != "ahead":
        return None
    # Update the simulator candidate only when proposing an upstream release.
    # Real hardware SDK is inherited via CrossPoint's pinned recursive submodules.
    branch = get(f"repos/{SIMULATOR}")["default_branch"]
    sim = get(f"repos/{SIMULATOR}/commits/{urllib.parse.quote(branch, safe='')}")["sha"]
    if not re.fullmatch(r"[a-f0-9]{40}", sim):
        raise ValueError("Unexpected simulator commit")
    if direction(SIMULATOR, pins["simulator"]["commit"], sim, get) != "ahead":
        sim = pins["simulator"]["commit"]
    return {"crosspoint": {"release": tag, "commit": candidate}, "simulator": {"commit": sim}}

def next_version(current):
    if not re.fullmatch(r"(?:0|[1-9][0-9]{0,3})(?:\.(?:0|[1-9][0-9]{0,3})){2}", current):
        raise ValueError("Invalid firmware version")
    parts = current.split(".")
    if int(parts[-1]) >= 9999:
        raise ValueError("Increment firmware version manually")
    parts[-1] = str(int(parts[-1])+1)
    return ".".join(parts)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", help="Explicit published upstream release tag (including prereleases)")
    parser.add_argument("--write", action="store_true", help="Write proposed lock and bump firmware patch version")
    args = parser.parse_args()
    pins = load_pins()
    result = propose(pins, tag=args.tag)
    if result is None:
        print("No forward CrossPoint update; pinned version retained.")
        return
    print(json.dumps(result, indent=2))
    if args.write:
        version = HERE / "VERSION"
        new_version = next_version(version.read_text().strip())
        LOCK.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        version.write_text(new_version + "\n", encoding="utf-8")

if __name__ == "__main__":
    main()
