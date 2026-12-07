# Akari (Light Up) (#9)

The server verifies eligible authored boards and generated candidates before storing immutable definitions.
The KOReader plugin can browse and download these boards under **Object placement**.
A bulb illuminates the entire uninterrupted row and column; a numbered wall
counts orthogonally adjacent bulbs. Lamps are shown as circles, lit tiles as gray,
and explicit no-lamp marks as dots. Existing checkpoints, sync and offline saves apply.

## Import a pack

Only import boards you created or have permission to use. The example below is
an original minimal rule-test fixture, not a challenging gameplay collection.

```json
[
  {
    "width": 5,
    "height": 1,
    "title": "Rule test",
    "clues": [-2, -2, 0, -2, -2],
    "sourceId": "rule-test-1",
    "sourceUrl": "https://example.test/local-board",
    "author": "Local author",
    "license": "CC0",
    "solution": "#x.x#"
  }
]
```

```sh
dotnet run --project apps/server -- akari-import --file /path/to/pack.json
```

A solution is optional; the exact proof counts up to two possible bulb placements.
A timeout or cancellation is not treated as proof. The default import budget is
15 seconds per board. Duplicate layouts share the same content ID and progress.
A fixture at 50×50 tests the proof engine on a forced board; it is **not** evidence
that difficult puzzles of this size can be generated or proven at useful rates.

## Native generation and inventory

The existing pinned Simon Tatham source revision is reused (MIT notice installed
beside the native executable). Its Light Up and combination source files are
checked by SHA-256. Each native candidate is independently proven by the C# solver.
A timeout, invalid candidate or nonunique result is never stored.

The Docker image leaves generation disabled by default to prioritize authored collections; set
`AkariGeneration__Enabled=true` to opt in. Set
`AkariGeneration__TargetPerDifficulty` (default 3),
`AkariGeneration__TimeoutSeconds` (default 20 seconds for generation and proof combined),
`AkariGeneration__ExpensiveTimeoutSeconds` (default 120 seconds for Hard at
40–50 and Medium at 45–50; never less than the normal timeout), and
`AkariGeneration__PollIntervalSeconds` (default 300). Both timeouts are bounded
to 1–1800 seconds. The budget is shared by native generation and exact proof;
a timeout in either phase never stores the candidate. Each cycle makes at
most one attempt per size/tier below stock target. Manual command:

```sh
docker exec kobo-logic-puzzles dotnet KoboLogicPuzzles.Server.dll akari-generate --size 25 --difficulty medium --seed 2
```

Use `--diagnostic true` to verify without adding a board. A stock/activity
summary is exposed at `/api/v2/akari/status` and on the dashboard.

### Initial feasibility benchmark

Pinned native source, seed 2, 20% initial black density, rotational symmetry,
8-second native timeout per attempt. Independent C# solver compiled against
.NET 11 with an equivalent proof budget. Timings in seconds, one sample each:

| Size | Easy gen | Medium gen | Hard gen | Maximum completed proof time |
|---|---:|---:|---:|---:|
| 25 | 0.043 | 0.438 | 0.865 | 0.017 |
| 30 | 0.101 | 0.409 | 1.542 | 0.003 |
| 35 | 0.149 | 1.446 | 3.730 | 0.012 |
| 40 | 0.235 | 1.456 | 4.306 | 0.009 |
| 45 | 0.347 | 3.254 | timeout | 0.045 |
| 50 | 0.629 | 5.105 | timeout | 0.296 |

All returned candidates had exactly one validated solution. This historical
single-seed benchmark is not a production success-rate guarantee. All six sizes
now support Easy, Medium and Hard; see the follow-up benchmark below.
Native tiers 0/1/2 map to
easy/medium/hard and basic logic/advanced logic/bounded lookahead; the native
solver uses only logical deductions, discount-set deductions, or recursion
bounded to depth 5 respectively. This is a proxy classification, not a
human-rated calibration; expert is not offered. Imported boards have a
provisional medium classification and report unknown solvability if the
independent simple proof branches.

In addition to local packs, eligible Akari collections are available through
Janko, Puzzle Team, KrazyDad, GrandGames and PuzzleKit according to the
[collection settings and limits](../Collections/README.md#existing-source-audit-for-the-six-additional-games).
The generation inventory counts only unstarted boards attributed to the local
native generator, not authored collection stock.

A follow-up medium-tier sample at 25, 35 and 50 using seeds 3 and 4 (12-second
native timeout) produced all six candidates, all independently proven unique.
Native times ranged from 0.41 to 7.63 seconds; verification took under 0.03 seconds
for these additional candidates. This modest sample is encouraging but not a
production-wide success-rate guarantee.


### Large Hard multi-seed benchmark

Rebuilt the pinned upstream revision using the Dockerfile's C compiler flags and
verified the upstream checksums. On Linux x86-64, ran native Hard (tier 2) for
decimal seeds 2–6 at each size, with a 120-second per-attempt ceiling and up
to two native processes concurrently. Then decoded each returned description
and ran the repository's independent Akari proof and mark validator under
.NET 11.0.0 with a 120-second proof budget. The timings below are wall-clock
seconds for those separate stages, not production end-to-end latency.

| Size | Seed | Native generation (s) | Exact proof (s) | Unique and valid |
| --- | ---: | ---: | ---: | --- |
| 45×45 | 2 | 5.701 | 0.074 | Yes |
| 45×45 | 3 | 5.231 | 0.010 | Yes |
| 45×45 | 4 | 5.948 | 0.006 | Yes |
| 45×45 | 5 | 5.120 | 0.018 | Yes |
| 45×45 | 6 | 5.340 | 0.008 | Yes |
| 50×50 | 2 | 8.632 | 0.299 | Yes |
| 50×50 | 3 | 9.771 | 0.019 | Yes |
| 50×50 | 4 | 8.347 | 0.004 | Yes |
| 50×50 | 5 | 8.251 | 0.013 | Yes |
| 50×50 | 6 | 8.643 | 0.009 | Yes |

Every candidate was generated, independently proven to have exactly one
solution, and passed complete mark validation (10/10). Even the slowest combined
sample was below 11 seconds on this host. The larger default budget leaves
headroom for slower home servers and harder seeds; it is a limit, not a delay
added to each successful puzzle. These ten samples do not establish a universal
success rate. For an end-to-end diagnostic benchmark on your own server:

```sh
for size in 45 50; do
  for seed in 2 3 4 5 6; do
    printf 'Size=%s Seed=%s\n' "$size" "$seed"
    time docker exec kobo-logic-puzzles dotnet KoboLogicPuzzles.Server.dll \
      akari-generate --size "$size" --difficulty hard --seed "$seed" --diagnostic true
  done
done
```

Diagnostics do not add boards to stock. A normal refill or manual generation
retains the independent exact proof requirement.
