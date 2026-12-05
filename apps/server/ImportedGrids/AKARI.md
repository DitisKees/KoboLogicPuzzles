# Akari (Light Up) — first implementation slice (#9)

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

Current limitation: medium is an uncalibrated rating; propagation-only solutions
are marked basic logic, and proofs using branching report unknown human solvability.
No external publisher refresh or automatic generation is enabled yet. The remaining
work for #9 includes evaluating the pinned upstream Light Up generator, large
board benchmark and classification, inventory/refresh, and real device testing.
