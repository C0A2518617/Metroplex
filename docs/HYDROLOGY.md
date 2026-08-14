# Hydrology and Water Utilities

The hydrology prototype derives all state from the authoritative terrain
heightfield. It does not write terrain heights and does not simulate rainfall,
free surfaces, flooding, erosion, or pipe pressure.

## Derived terrain state

Resident terrain pages form a deterministic rectangular sample region. The
prototype uses one hydrology cell per terrain height sample, including the
duplicated page border samples. Global integer sample coordinates make page
seams continuous; a neighbor across `page A -> page B` is the same logical
sample rather than an artificial wall.

Each valid cell chooses one D8 downstream neighbor. The candidate with the
largest positive drop divided by orthogonal/diagonal distance wins. Equal
height neighbors are eligible only when their `(global_z, global_x)` ordering
is lower than the current cell. This strictly decreases the tie rank and
prevents plateau cycles. A cell without a candidate is a closed depression,
unless it is on the outer resident region boundary, where it is a boundary
outlet.

Accumulation starts at one unit per cell and is propagated in deterministic
descending-height order. The values are a contributing-area proxy, not cubic
meters per second. The terminal sink coordinate hashes to the watershed ID.
River candidates are diagnostic edges whose upstream accumulation reaches the
stream threshold. The thresholds are 8, 32, and 128 cells for stream, river,
and major-river classes. RiverValley renders from the river threshold.
Ordinary detailed terrain requires four times the major-river threshold and
the 256 km overview requires eight times it. Visual ocean / lake / river classification
does not invent a second predicate: `classify_water_sample` consumes height,
fixture, and this accumulation.

Runtime streaming computes a water page only after its full 3 x 3 terrain halo
is resident. Adding a page requeues affected neighbors. This fixes the halo
size for a rendered page and prevents camera residency from changing an
already-visible river at a seam.

`HydrologySystem::rebuild_after_terrain_edit` recomputes the active resident
hydrology region after a terrain edit. This is deliberately bounded by
residency rather than by the theoretical sparse world. Its metrics report the
changed-page cells separately from the recomputed resident region; a later
phase can replace this with a dependency-indexed downstream queue or sliced
jobs without changing the cell representation.

## Utility networks

`WaterNetwork` is a stable-ID graph of nodes, aggregate-capacity pipes, water
sources, and population/demand nodes. A deterministic shortest-hop allocation
processes demand IDs in ascending order, then source IDs, and consumes residual
pipe/source capacity. Therefore delivered water never exceeds source or pipe
capacity. `derive_population_water_demand` converts chunk population into one
aggregate demand per chunk; the default prototype unit is one demand unit per
person per utility interval.

`SewageNetwork` uses the same abstract graph in the reverse semantic direction:
population usage generates sewage, pipes collect it, and treatment nodes consume
it up to their aggregate capacity. Generated = treated + unhandled in the
current no-storage prototype. Pipe direction is abstract connectivity; gravity
and hydraulic slope are intentionally not modeled yet.

## Debug and benchmark use

The executable accepts `--hydrology-debug`. Terrain page visual values then
show stream/major-river cells in blue and sinks in red. Raising, lowering,
flattening, or smoothing terrain rebuilds the resident hydrology snapshot and
logs changed pages, affected cells, recomputed cells, and update time.

```text
metroplex.exe --hydrology-debug
metroplex_benchmark hydrology 100000 --json
metroplex_benchmark water 100000 --json
metroplex_benchmark sewage 100000 --json
```

The benchmark's 1K/10K/100K page labels are addressable-world scale labels.
The hydrology work itself is intentionally limited to a bounded resident
sample window, and the JSON reports both addressable and resident pages.

In the development executable, `U` selects water-pipe placement and `Y`
selects sewage-pipe placement. Click once for the start node and again for the
end node. `V` places a reservoir-like debug source, `P` places an aggregate
population demand (100 prototype residents), `K` places treatment capacity,
and `Esc` returns to road mode. These placements are runtime debug entities;
they are not final UI or serialized world content yet.

Full dynamic rivers, flood waves, rainfall, erosion, sediment, pumps,
contamination, and animated water remain out of scope.
# Persistence boundary

Hydrology solutions are derived from authoritative terrain configuration and
edited pages. They are reconstructed after load and are not stored as a
second source of truth.
