# Land Value / Property Market prototype

`LandValueSystem` is a chunk-level, use-specific market signal. It owns the
authoritative smoothed values for Residential, Commercial, Industrial, and
Mixed use. Values are normalized to `[0, 1]`; `general_value` and
`dominant_use` are diagnostics derived from those four values.

## Signals and separation

Each use has an explicit weighted contribution vector. The signals are:

* accessibility, employment, income, infrastructure, terrain, and road access;
* residential demand and housing pressure;
* services pressure for Commercial;
* manufacturing pressure and freight access for Industrial;
* a geometric mean of passenger/customer access and R/C signals for Mixed;
* congestion as a use-specific penalty.

R/C/I do not share one attractiveness scalar. Passenger access and housing
pressure can lift Residential, customer access and services unmet demand can
lift Commercial, while freight/road access and manufacturing pressure can lift
Industrial. The benchmark includes a central commercial district, a
residential suburb, an industrial corridor, and a distressed district, and
reports the four values separately.

The authoritative update is periodic and deterministic:

```text
instantaneous[use] = clamp01(sum(weight[use][signal] * signal))
value[use] += smoothing_rate * (instantaneous[use] - value[use])
development_modifier = clamp(1 + strength * (2 * value - 1), min, max)
density_preference = clamp(1 + strength * (2 * value - 1), min, max)
```

The development modifier affects only R/C/I development pressure. Zoning is
applied afterward, so a prohibited use keeps its latent value and reports
blocked pressure; permission does not create demand. Density preference is
fed into generalized land-use capacity through a bounded, gradual feedback
state. Civic land is not modified by land value.

## Update order and persistence

The intended order is economy/services, housing, land value, generalized land
use, then derived building projection. Land value stores its smoothing state,
external normalized inputs, update phase, diagnostics, and configuration in
the `LandValue` save section. Derived heatmaps, building pages, and renderer
buffers are rebuilt after load.

The continuation contract is:

```text
1000 ticks -> save/load -> 1000 ticks == 2000 uninterrupted ticks
```

## Diagnostics and benchmark

The interactive app shows use-specific overlays with `F1` Residential, `F2`
Commercial, `F3` Industrial, and `F4` Mixed; `Esc` hides the overlay.

```powershell
metroplex_benchmark land_value 10000000 --chunks 4096 --ticks 10000 --json
metroplex_benchmark land_value 10000000 --chunks 4096 --ticks 10000 --demand-shock --json
metroplex_benchmark land_value 10000000 --chunks 4096 --ticks 10000 --supply-shock --json
```

The benchmark reports min/mean/max per use, four district samples,
land-value and closed-loop time per tick, state memory, deterministic hash,
and `geographically_distinct`. The latter is true only when the commercial
core is more commercial than the industrial corridor, the industrial corridor
is more industrial than the core, and the residential suburb is more
residential than the distressed district.
