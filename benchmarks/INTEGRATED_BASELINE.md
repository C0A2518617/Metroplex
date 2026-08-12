# Integrated Lifecycle Baseline

Measured on 2026-08-12 in Release mode on the local development machine.
Values are observations for regression comparison, not universal budgets.

Command:

```text
metroplex_benchmark lifecycle 100000 --population 100000 --chunks 64 --ticks 128 --scenario all --json
```

All twelve standard scenarios returned `stable=true`,
`deterministic=true`, `save_continuation=true`, and `pass=true`.

| Scenario | runtime ms | peak unemployment | peak housing vacancy | peak road V/C | peak freight cost | peak water unmet | peak power unserved | peak fiscal stress | memory bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Baseline Growth | 61.95 | 0.134255 | 0.131667 | 36.826611 | 14.816008 | 0 | 0 | 0 | 326488 |
| Mature Stable City | 59.54 | 0.134255 | 0.131667 | 36.826611 | 14.816008 | 0 | 0 | 0 | 326488 |
| Housing Boom | 60.03 | 0.214207 | 0.131667 | 57.351548 | 14.766359 | 0 | 0 | 0 | 326488 |
| Economic Recession | 60.01 | 0.134255 | 0.131667 | 33.671566 | 14.915574 | 0 | 0 | 0 | 326488 |
| Industrial Decline | 60.68 | 0.134255 | 0.131667 | 36.824377 | 14.816206 | 0 | 0 | 0 | 326488 |
| Infrastructure Constraint | 61.63 | 0.134255 | 0.131667 | 37.431267 | 14.802764 | 70000 | 76664.896 | 0 | 326488 |
| Traffic Crisis | 60.68 | 0.134255 | 0.131667 | 230.144669 | 14.816008 | 0 | 0 | 0 | 326488 |
| Freight Crisis | 59.85 | 0.134255 | 0.131667 | 36.140869 | 14.931620 | 0 | 0 | 0 | 326488 |
| Fiscal Crisis | 60.38 | 0.134255 | 0.131667 | 36.826611 | 14.816008 | 0 | 0 | 0.789977 | 326488 |
| Boom-Bust-Recovery | 59.78 | 0.214207 | 0.131667 | 57.351548 | 14.830454 | 0 | 0 | 0 | 326488 |
| Regional Divergence | 60.03 | 0.134255 | 0.131667 | 36.819657 | 14.817101 | 0 | 0 | 0 | 326488 |
| Long-Term Equilibrium | 59.87 | 0.134255 | 0.131667 | 36.826611 | 14.816008 | 0 | 0 | 0 | 326488 |

The short fixture intentionally has a heavily loaded road network; the
absolute V/C is useful for detecting relative crisis amplification, not as a
calibrated traffic target. The full JSON output also records final and replay
hashes for exact reproduction.

## Existing scale checks

The `building_development` workload was also measured in Release at 64 ticks
with 10M population. Candidate evaluation remained bounded at 256 while
possible candidates scaled with chunks:

| chunks | runtime ms | update ms | possible candidates | evaluated candidates | memory is reported by lifecycle |
|---:|---:|---:|---:|---:|---|
| 1,000 | 205.35 | 0.669 | 4,000 | 256 | yes |
| 4,000 | 970.29 | 3.101 | 16,000 | 256 | yes |
| 16,000 | 4,637.59 | 14.886 | 64,000 | 256 | yes |
| 64,000 | 20,744.33 | 38.137 | 256,000 | 256 | yes |

The 64-chunk 10,000-tick building run completed with finite state,
8,748 starts, 8,742 completions, and 13 abandonments. The 64-chunk 10,000-
tick save/load run produced matching continuation and uninterrupted hashes.

The integrated 64-chunk, 100,000-population, 10,000-tick baseline completed
in 4,978.19 ms with matching replay/save hashes, 4,255 starts, 4,255
completions, and 57 abandonments. The equivalent Fiscal Crisis run completed
in 4,951.85 ms and reached fiscal stress 1.0 with zero cash while remaining
stable and deterministic. A 10M-population, 1,024-chunk baseline completed
256 ticks in 1,505.84 ms with 5,215,768 bytes of estimated state memory and
matching hashes. The 10,000-tick version exceeded the 120-second validation
budget and is retained as a scale-budget finding rather than a PASS result.
