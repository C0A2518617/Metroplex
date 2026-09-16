# Building Visual Pipeline

The building renderer is a derived visual layer. Simulation records keep land
use, capacity, occupancy, development state, age, condition, and mixed-use
composition; `BuildingInstance` keeps only render metadata and never becomes a
second simulation authority.

## Selection and variation

`GeneralizedLandUseVisualProjection` selects a compatible archetype from use,
density, lot fit, and deterministic seed. When Building Development is
available, the selection also reads the matching record's condition, age, and
mixed-use composition. Land value is read through the existing Land Value
system. The visual seed is derived from world seed, chunk, lot, and archetype
ID, so reload and replay produce the same result.

Each instance carries four-class value/age/condition metadata and deterministic
material, roof, window, prop, rotation, and scale variation. These fields are
packed into a 32-bit GPU flag word. The simulation state hash does not include
any of these fields; changing the asset catalog or shader variation cannot
change population, economy, development, or finance state.

## LOD and instancing

Instances are assigned Near, Medium, or Far metadata from the projected density
class. DX12 uploads three page-local instance batches and emits at most one
draw per non-empty LOD batch per visible page. The current prototype uses the
shared low-poly building mesh for all three batches; separate mesh payloads and
camera-distance hysteresis are reserved for a later asset-format phase.

Authored growable assets use a dedicated DEFAULT-heap world mesh. A visual-only
revision ignores simulation age, occupancy, and condition; it changes for
placement, immutable Asset binding, terrain grounding, utility facilities, and
one of 16 bounded construction-progress steps. The mesh is never appended to
transient road, zoning, facility, rail, or cursor previews. Pointer movement,
overlay refreshes, and ordinary occupancy ticks therefore no longer rebuild,
copy, or upload the whole city.

At the 3 km District boundary the detailed authored mesh is replaced by a
camera-independent overview snapshot of the same parcel footprints, rotations,
floor-derived heights, construction state, land use, and stable visual seeds.
City and Metropolitan therefore retain the real city silhouette rather than a
generated density tile. This overview revision changes with building geometry,
not with population or occupancy ticks.

The GPU instance layout is 40 bytes: position, rotation/scale, archetype size,
asset ID, and packed visual flags. Missing asset IDs fall back to the first
validated catalog asset. An empty or invalid catalog is rejected at projection
construction, preventing a renderer crash or an unbounded fallback loop.

## Validation

The visual tests cover catalog validation, stable generalized lots, deterministic
reload, visual metadata bounds, non-zero variation, and the 40-byte GPU ABI.
The DX12 smoke path also compiles the new `INSTANCE_FLAGS` input and shader
binding. Use:

```text
metroplex_benchmark buildings 100000 --chunks 64 --ticks 1 --json
ctest --test-dir build/debug -C Debug --output-on-failure
ctest --test-dir build/release -C Release --output-on-failure
```

The benchmark reports CPU instance memory, GPU instance memory, shared mesh
memory, draw count, capacity error, projection time, and a deterministic state
hash. The reported GPU memory is the instance upload estimate; it is not a
process RSS or complete VRAM measurement. The current Release 10M/4,096/1-tick
sample reports 144,750 instances, 12,191,256 CPU instance bytes, 10,422,000
GPU instance bytes, and 77.7723 ms projection time.
