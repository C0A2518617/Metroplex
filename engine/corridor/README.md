# Corridor

Satellite for `engine/corridor`. Player-facing roads: `docs/01_GAME_DESIGN.md`. Mesh LOD: `CorridorRenderLod` in `docs/02_TECHNICAL.md`.

Phase 1 introduced the asset-to-runtime boundary without changing placed-road
or save representation:

```text
built-in CorridorDefinition
        -> deterministic compile
        -> RuntimeCorridorType
        -> RoadProfile compatibility adapter
        -> existing RoadNetworkSource / CSR / rendering / zoning
```

The four legacy road profiles remain stable compatibility keys for existing
saves and APIs. Their width, directional capacity, free-flow cost, visual
style, and zoning access now originate in compiled corridor definitions.
Segments still retain explicit capacity and free-flow overrides, so existing
cities and fixtures behave exactly as before.

The locked future authoring policy is left-hand traffic by default with a
world-level right-hand option, a corridor centreline reference, 1 world unit
toward 1 metre through an explicit migration phase, 0.1 metre editor
quantization, aggregate directional routing, revision-pinned assets with
explicit upgrades, and rejection of unsupported new intersections. Width
quantization is intentionally not applied to the legacy built-ins during
Phase 1 because preserving their current 0.80/1.05/1.35/2.00 world widths is
the compatibility requirement.

Phase 2 compiles arbitrary ordered element lists into runtime bands. Width and
left/right extents are derived from those elements, while an optional offset
keeps an asymmetric cross section aligned to its authoritative corridor
centreline. Building-access and zoning edges are retained independently for
the left and right sides. Vehicle lanes are projected into one directional
aggregate for each existing CSR edge, carrying lane count, capacity, maximum
speed, and mode mask without changing CSR topology.

The Phase 2 `RoadSegmentCorridorBinding` remains a derived pointer view. It
allows arbitrary compiled corridors to be exercised by the road network while
leaving `RoadSourceSegment` and CSR topology unchanged. Legacy-profile
bindings retain explicit saved capacity and free-flow overrides.

Phase 3A projects runtime bands into a centreline sweep mesh. Near detail keeps
element bands, element seams, and automatic lane markings; medium detail drops
non-marking seams; far detail collapses to one ribbon. Each cross-section uses
the runtime's independent left/right extents, and each offset edge follows the
existing terrain or fixed-elevation contract. Bridge decks sweep the same
section, while existing piers and tunnel portals use the runtime width.

Phase 3B replaces the legacy shared junction fan at degree-three and higher
at-grade nodes. Connected corridors are stably ordered by outward angle and
segment ID. Their real asymmetric left/right boundaries determine bounded
cutback mouths and a deterministic node footprint, which is triangulated into
an independently cached junction mesh. Segment sweeps are clipped at the same
mouths, eliminating gaps and centreline overlap. Acute and nearly parallel
approaches clamp the miter distance; invalid or self-intersecting outlines use
a deterministic convex-hull fallback.

The node cache owns lane endpoint and possible movement descriptors as future
signal/lane-connector input, but Phase 3B does not add lane movements to the
global routing CSR. A segment edit invalidates its endpoint nodes and the
segments connected to those nodes only. The Phase 5A presentation pass now
derives Japanese road markings and junction presentation controls without
changing that routing state: local streets omit an automatic centre line,
priority intersections mark only minor approaches, and rendered crossings
connect to curb ramps and tactile warning paving. Signalized presentation
nodes also derive signal heads, but phase timing and turning simulation remain
later work. Longitudinal paint now carries a junction-mouth
clearance so it ends before those crossings. Collector-and-larger roads derive
spaced street lights, arterials derive pedestrian fences, and highways derive
guardrails. Near detail additionally derives speed-limit signs from the
compiled lane speed, hydrants on pedestrian streets, and protective bollards
at crossing landings. Nearly straight degree-two connections with unequal
cross-sections use a bounded taper between their exact sweep mouths instead of
an abrupt width step. All of these are LOD-aware render geometry rather than
persisted assets.

Phase 3.5 adds a separate Corridor save section without changing the Roads
section or `RoadSourceSegment`. Every placed segment persists an asset UUID and
pinned revision, while every city-catalog `CorridorDefinition` revision is embedded in
the city, including historical revisions not currently placed. Load resolves the embedded revision first, then an exact external
revision, then the built-in compatibility profile. Runtime registry indices and
pointers are always rebuilt and never serialized. Saves from format 14/15 have
no Corridor section and migrate their four `RoadProfile` values to built-in
revision 1 while preserving explicit legacy capacity and cost.

This makes existing roads immune to external asset edits or deletion. A rev1
road remains rev1 after the author creates rev2, and only newly bound segments
use rev2. The renderer and direction-aggregated CSR consume the reconstructed
pointer bindings; content hashes make cache invalidation independent of pointer
identity.

Phase 4 exposes that runtime through `RoadBuilderEditor`. A built-in preset is
copied into the metric authoring scale, then its ordered vehicle-lane,
sidewalk, median, and shoulder elements can be added, removed, duplicated,
reordered, and edited at 0.1 metre precision. The v1 editor also owns lane
direction, speed, allowed modes, independent access/zoning flags, validation,
compile preview, names, and immutable revision creation. Decoration, parking,
rail, signals, and intersection policy remain outside the v1 surface.

The WebView `My Roads` catalog selects a pinned UUID/revision and sends it with
the existing road placement command. New pieces receive that revision, while
segments created by splitting an existing road inherit the existing road's
binding. The resulting bindings feed the same CSR, segment sweep, junction
cache, and Save v16 path. A fresh-process E2E fixture covers a four-lane,
median-separated, asymmetric road connected by a curve to a built-in road and
checks both saved revisions, routing aggregation, and junction regeneration.
