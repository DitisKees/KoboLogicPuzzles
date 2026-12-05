# Akari (Light Up) (#9)

The server verifies an authorized local pack before storing immutable definitions.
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
`AkariGeneration__TimeoutSeconds` (default 20 for generation and proof combined)
and `AkariGeneration__PollIntervalSeconds` (default 300). Each cycle makes at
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

All returned candidates had exactly one validated solution. No claim is made
about overall success rates based on this single seed. Hard generation at
45 and 50 is deliberately not offered yet. Native tiers 0/1/2 map to
easy/medium/hard and basic logic/advanced logic/bounded lookahead; the native
solver uses only logical deductions, discount-set deductions, or recursion
bounded to depth 5 respectively. This is a proxy classification, not a
human-rated calibration; expert is not offered. Imported boards have a
provisional medium classification and report unknown solvability if the
independent simple proof branches.

No publisher refresh is enabled for Akari until its format and permission
are verified. Real Kobo/Android acceptance testing is still required.

A follow-up medium-tier sample at 25, 35 and 50 using seeds 3 and 4 (12-second
native timeout) produced all six candidates, all independently proven unique.
Native times ranged from 0.41 to 7.63 seconds; verification took under 0.03 seconds
for these additional candidates. This modest sample is encouraging but not a
production-wide success-rate guarantee.
