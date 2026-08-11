# Terrain

`TerrainHeightfield` is the authoritative prototype terrain state. It owns sparse resident pages addressed by signed integer `TerrainPageCoord`; page coordinates are deliberately independent from simulation chunks and rendering pages.

The current prototype uses 33 x 33 float32 samples at configurable spacing. Adjacent pages duplicate their edge samples, but generation uses one global integer sample coordinate, so both copies are identical. `sample_height` performs deterministic bilinear interpolation and returns an explicit resident, non-resident, or invalid-coordinate status. Gradient and normal queries differentiate the same four samples.

`update_residency` simulates camera-relative streaming by generating deterministic pages entering a square radius and releasing pages leaving it. There is no disk format yet. Each page carries a version and dirty flag so future local editing can invalidate render meshes, road elevation profiles, and water consumers without making rendering authoritative.

`road_elevation` consumes terrain queries without changing road topology. Follow-terrain roads record page dependencies and slope diagnostics; fixed-elevation roads do not query terrain. Terrain editing, earthworks, hydrology, and final bridge/tunnel design remain later phases.
