# Terrain

`TerrainHeightfield` is the authoritative prototype terrain state. It owns sparse resident pages addressed by signed integer `TerrainPageCoord`; page coordinates are deliberately independent from simulation chunks and rendering pages.

The current prototype uses 33 x 33 float32 samples at configurable spacing. Adjacent pages duplicate their edge samples, but generation uses one global integer sample coordinate, so both copies are identical. `sample_height` performs deterministic bilinear interpolation and returns an explicit resident, non-resident, or invalid-coordinate status. Gradient and normal queries differentiate the same four samples.

`update_residency` simulates camera-relative streaming by generating deterministic pages entering a square radius and releasing pages leaving it. The versioned world-save format stores the terrain generator configuration and edited sparse pages, never GPU meshes or hydrology caches. Procedural untouched pages are regenerated from the saved seed and parameters. Each page carries a version and dirty flag so local editing invalidates render meshes, road elevation profiles, and water consumers without making rendering authoritative.

`terrain_edit` applies journaled raise/lower, flatten, and two-pass smooth brushes in global sample space. Shared borders are updated identically, changed page versions invalidate only derived meshes, and edited pages survive nonresident streaming in sparse backing storage.

`road_elevation` consumes terrain queries without changing road topology. `RoadTerrainDependencyIndex` performs changed-page-to-road invalidation and updates 3D traversal costs without rebuilding CSR adjacency. `road_construction` reports prototype slope, cut/fill, difficulty, and advisory surface/bridge/tunnel classifications. `WaterGeographySnapshot` is a derived resident-cell model that distinguishes ocean, lake, and river cells, provides O(1) cell lookup, and feeds the water surface render mesh. Hydrology remains bounded by residency; rainfall, flood waves, erosion, sediment, and hydraulic pressure are separate later systems.
