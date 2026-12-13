#!/bin/sh
# Extract the exact, vendored upstream release for all four native generators.
set -eu

destination=${1:?Usage: extract-puzzles.sh destination-directory}
script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
archive="$script_dir/Native/puzzles-20261129.8291b01.tar.gz"
sha256=6692bd2f089c92a7fa912c5c6de32a595d20eafe422cc130f027c0349192b7e1

mkdir -p "$destination"
if [ -n "$(ls -A "$destination")" ]; then
    echo "Source destination must be empty: $destination" >&2
    exit 1
fi

printf '%s  %s\n' "$sha256" "$archive" | sha256sum --strict --check
tar -xzf "$archive" --strip-components=1 -C "$destination"
