# Hashi generation and validation

The server image builds a small native wrapper around Simon Tatham’s Bridges engine. C# checks the exported solution, proves uniqueness, and rates puzzles from a separate deduction trace. The Docker build uses the shared [pinned upstream release `20261129.8291b01`](../Native/README.md), verifies each compiled upstream source against its SHA-256 digest, and includes the upstream MIT notice beside `/app/hashi/bridgegen`. [Upstream project](https://www.chiark.greenend.org.uk/~sgtatham/puzzles/) · [Build checksums](Native/upstream.sha256)

## Exact validation and rating

The importer checks the supplied assignment against the clues, nearest-neighbor geometry, crossing constraints, and connectivity. Exact validation independently searches the possible counts of 0, 1, or 2 for every edge. A candidate is unique once the search exhausts all alternatives and the sole assignment matches the checked solution. The search stops after two solutions. A timeout after finding one solution leaves uniqueness unverified. [Candidate importer](HashiCandidate.cs) · [Exact solver](HashiExactSolver.cs)

The classifier records island quotas, crossing exclusions, isolated-pair and group exclusions, bridge budgets, and forced exits. Optional depth-one lookahead tests a count and records the contradiction that proves it impossible. The solvability labels distinguish basic and advanced logic, bounded lookahead, exhaustion of the implemented techniques, and an unknown result. The difficulty score combines technique weights and deduction effort. The ranges are 0–35 easy, 36–59 medium, 60–79 hard, and 80–99 expert. Player testing on the Kobo will calibrate these thresholds. [Difficulty classifier](HashiDifficultyClassifier.cs)

## Feasibility results

The three-minute sweep used 18 candidates for each grid size, with requested densities of 10% and 20%, expansion of 10%, upstream difficulties 0 through 2, and seeds 101 through 103. All 126 candidates proved unique. They contained 124 distinct layouts, and each size yielded at least one hard or expert board that the classifier solved with deductions alone and that met the density floor below. The timings describe the original feasibility tools on a Linux x86-64 Intel i5-4200M.

| Grid | Generation median / max | Exact max | Classifier max | Easy / medium / hard / expert | Original stock candidates |
| --- | ---: | ---: | ---: | ---: | ---: |
| 20×20 | 5.9 / 30.9 ms | 2.5 ms | 5.0 ms | 6 / 9 / 2 / 1 | 2 |
| 25×25 | 25.7 / 252.6 ms | 9.6 ms | 19.1 ms | 2 / 13 / 1 / 2 | 1 |
| 30×30 | 61.2 / 344.7 ms | 6.7 ms | 9.9 ms | 6 / 10 / 1 / 1 | 1 |
| 35×35 | 110.8 / 1442.4 ms | 18.3 ms | 17.5 ms | 2 / 13 / 2 / 1 | 3 |
| 40×40 | 757.2 / 2037.0 ms | 15.6 ms | 22.1 ms | 1 / 15 / 1 / 1 | 2 |
| 45×45 | 1204.4 / 5473.7 ms | 14.4 ms | 29.0 ms | 5 / 9 / 4 / 0 | 3 |
| 50×50 | 2974.2 / 41662.8 ms | 27.4 ms | 43.3 ms | 3 / 10 / 2 / 3 | 2 |

The generator peaked at 2.2 MiB of resident memory. The process that validated and classified the original run peaked at 20.2 MiB. The 50×50 board with seed `00000067`, requested density 10%, expansion 10%, and upstream difficulty 2 has 250 islands and rates hard using advanced logic. Repeating its seed produced the same clues and solution.

The original stock counts apply the density floor, deduplicate by content hash, and count Hard and Expert candidates solved with Basic or Advanced logic.

The C# port matched the reference results for 638 generated candidates, including 469 distinct layouts, and 1,884 small-board fixture cases. The comparison covered solution counts, assignments, hashes, and rating statistics. The .NET suite includes seeded fixtures for all seven sizes. The original benchmark tools and reproduction instructions are preserved in the local `hashi-feasibility` branch at `920d58f`. [Seeded fixtures](../../../tests/server/HashiFixtures.json) · [.NET tests](../../../tests/server/HashiTests.cs)

```sh
dotnet test KoboLogicPuzzles.slnx
docker build --platform linux/amd64 -t kobologicpuzzles-hashi:local apps/server
docker run --rm --network none --entrypoint /app/hashi/bridgegen \
  kobologicpuzzles-hashi:local 50 10 10 2 00000067
```

## Background inventory

- Keep a separate target for each grid size, difficulty, and solvability combination. Initial targets cover Easy and Medium with Basic logic, Hard and Expert with Advanced logic, and Expert with Bounded lookahead at every size. Further combinations get their own target when a verified board with a difficulty rating turns up. Require at least 25 islands and at least 4% actual density.
- Run one candidate at a time with a 128 MiB address-space limit for the native helper. Background verification starts with up to five seconds per solver stage. After a pass, at most one candidate for a remaining shortfall can retry verification with the full configured stage budget.
- Rotate through sizes and ratings with a shortfall. Try different generator settings for each target and favor those with the best verified yield for their runtime. Tuning history starts fresh when the server restarts. Store a candidate in its verified combination when that combination needs stock. Productive passes continue immediately while there is room and stock to fill. Idle passes and passes that add no puzzles wait for the configured polling interval.

The server image enables the worker by default. Local .NET runs can enable it with `HashiGeneration__Enabled=true` and set `HashiGeneration__ExecutablePath` to the compiled helper. The worker and CLI use one lock file beside the database. The operating system releases the lock when its holder exits. The inventory cap applies to unstarted stock for each size. Saved and completed boards retain their definitions.

| `HashiGeneration` setting | Default |
| --- | --- |
| `Sizes` | 20, 25, 30, 35, 40, 45, 50 |
| `Densities` | Hard and Expert use 10% and 20%. Easy and Medium also try 8% at 20×20 and 6% at larger sizes. Medium/Advanced Logic also tries 4% and 5% from 30×30. An explicit list applies to all tiers. |
| `Difficulties` and `Solvabilities` | `Easy`, `Medium`, `Hard`, `Expert` and `BasicLogic`, `AdvancedLogic`, `BoundedLookahead` |
| `Expansion` | 10 percent. Background Medium/Advanced Logic stock also tries 1 percent and, from 30×30, 0 percent when the setting is omitted. |
| `UpstreamDifficulty` | Background Basic Logic stock samples levels 0–2. Other stock uses level 2. An explicit value fixes the level for all tiers. The CLI defaults to 2. |
| `TargetPerDifficulty` and `LowWatermark` | 50 unstarted puzzles per size, difficulty, and solvability combination. The default refill threshold is one below the target. |
| `MaxUnstartedPerSize` and `AttemptsPerSize` | A total cap of 1,000 unstarted puzzles per size and 10 attempts per size per pass |
| `StageTimeoutSeconds` and `PollIntervalSeconds` | 360 seconds per stage and a 600-second delay when a pass adds no puzzles or finishes replenishing |

The density floor can be set with `MinIslands` and `MinDensityPercent`. For Compose array settings, set indexed environment keys such as `HashiGeneration__Sizes__0: "20"` and `HashiGeneration__Sizes__1: "50"`. The worker checks all configured targets on startup. To use the defaults after an Expert-only run, clear the `Sizes`, `Difficulties`, `Solvabilities`, and stock limit overrides. Progress saved to the server removes a board from the unstarted stock and can trigger a refill. To pause automatic replenishment, set `HashiGeneration__Enabled=false`.

Inspect each combination's live count and target at `/api/v2/hashi/status`. The CLI reads persisted stock and reports the outcome of the requested generation. `--diagnostic true` checks the seed, uniqueness, and rating without adding stock. Remove that option to store a verified puzzle that meets the density floor and inventory cap. CLI generation shares the worker lock, so it may report `busy` during a replenishment pass.

```sh
docker compose -f apps/server/compose.example.yaml exec server \
  dotnet KoboLogicPuzzles.Server.dll hashi-status
docker compose -f apps/server/compose.example.yaml exec server \
  dotnet KoboLogicPuzzles.Server.dll hashi-generate --size 50 --seed 00000067 --density 10 --diagnostic true
```
