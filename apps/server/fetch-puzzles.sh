#!/bin/sh
# Fetch the published source archive for the pinned upstream revision:
# 616da16f25da428ccda805536209095bd062676e (2026-09-23).
# Archive digest is also recorded by Homebrew and FreeBSD Ports.
set -eu

destination=${1:?Usage: fetch-puzzles.sh destination-directory}
name=puzzles-20260923.616da16.tar.gz
sha256=cc419c8060b4e22be398aa03e30651fbce146eee510645c303fb6f5f1b77b78e

mkdir -p "$destination"
if [ -n "$(ls -A "$destination")" ]; then
    echo "Source destination must be empty: $destination" >&2
    exit 1
fi

archive=$(mktemp)
trap 'rm -f "$archive"' EXIT
trap 'exit 1' HUP INT TERM

# The FredyGames distribution republishes this exact upstream snapshot with
# the same SHA-256 in its published build script. All sources must provide the exact same archive. Never use an unversioned
# tarball or relax checksum validation when the upstream host is unavailable.
for mirror in \
    'https://www.chiark.greenend.org.uk/~sgtatham/puzzles' \
    'https://fredygames.com/bundles/sgt-net/src' \
    'https://mirror.amdmi3.ru/distfiles'
do
    echo "Fetching $name from $mirror"
    if curl --fail --location --silent --show-error --retry 2 --connect-timeout 15 --max-time 120 \
        --output "$archive" "$mirror/$name" &&
        printf '%s  %s\n' "$sha256" "$archive" | sha256sum --strict --check
    then
        tar -xzf "$archive" --strip-components=1 -C "$destination"
        exit 0
    fi
done

echo "Could not download the verified pinned puzzle source archive." >&2
exit 1
