# Asset Runtime

Metroplex building assets use a shared runtime registry. Source `.mtx` records live in `assets_source/buildings`; they are discovered by directory rather than named in C++.

An asset contains stable `AssetId`, name, one of seven archetypes (detached house, apartment, office, retail, factory, warehouse, civic), three mesh/LOD references and thresholds, wall/roof/window `MaterialId`s, footprint/floor limits, attachment slots, tags and author/source/license provenance.

`AssetRuntimeRegistry` rejects zero or duplicate IDs/names, missing materials, invalid footprints/floors and invalid LOD ranges. Loading is transactional: one malformed `.mtx` leaves the old registry intact. `AssetRegistryMetrics` reports asset, attachment-slot and shared mesh-LOD counts.

Runtime building variation is deterministic from `BuildingEntity::variation_seed`; material, roof, window and prop variants do not change on reload. The authored growable projection hashes the full seed before selecting one of four restrained height bands and four rooftop-equipment silhouettes, avoiding the former small-ID bias that made early-city buildings identical. Asset/Material/LOD batch keys collapse many instances into shared draws. The authoritative building points to the asset; mesh data and GPU resources are reconstructible caches and are not part of a save.

Current limitations: `.mtx` is a strict text v1 interchange record rather than a packed production binary, and all seven archetypes currently share one procedural geometry family with dimensions/material selection providing differentiation. Registry boundaries permit replacing individual mesh references without changing simulation or save identities.
