# Pinned Simon Tatham puzzle sources

The four native helpers (Bridges/Hashi, Loopy/Slitherlink, Tents and Light Up/Akari) share the unmodified upstream release archive `puzzles-20261129.8291b01.tar.gz`.

- Upstream: https://www.chiark.greenend.org.uk/~sgtatham/puzzles/
- Release: https://www.chiark.greenend.org.uk/~sgtatham/puzzles/puzzles-20261129.8291b01.tar.gz
- SHA-256: `6692bd2f089c92a7fa912c5c6de32a595d20eafe422cc130f027c0349192b7e1` (also published in the Homebrew puzzles formula).
- License: upstream MIT notice is included in the archive and copied alongside each compiled helper.

The source archive is committed so an older version remains reproducibly buildable even if upstream removes the download. Docker extracts and checks the exact archive via `extract-puzzles.sh`, checks each helper's existing individual source hashes and applies our Tents patch before compiling. It never uses an unversioned download.

For an upgrade, verify the release archive's published digest, replace the archive and update the extractor pin and `TathamUpstream.Version`. Compare individual source checksums against the verified archive (before applying patches), review changes, and update any changed checksums only after review. Run all native generator smoke tests and managed solution verification. Keep historical versions in existing puzzle records and bundled collection documentation unchanged.
