# Corridor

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

The Phase 2 `RoadSegmentCorridorBinding` is intentionally non-persistent. It
allows arbitrary compiled corridors to be exercised by the current road
network while leaving `RoadSourceSegment`, existing saves, and legacy profile
overrides unchanged. Unbound segments continue to use their explicit saved
capacity and free-flow cost.

Generated band meshes, generated lane-aware junctions, persistent custom asset
selection, and the Road Builder UI belong to later phases. The renderer may
continue using the legacy ribbon during Phase 2.
