# Visual Rendering Baseline

Metroplex keeps the low-poly/instanced renderer as the source of truth. Buildings are projected into resident chunk pages, grouped by asset/material/LOD batch, and rendered through the shared building texture array. The generalized catalog now exposes reusable shape, roof, facade and attachment families rather than one-off meshes.

The building shader applies a bounded directional + hemisphere lighting term and deterministic value/age/condition tint. This is intentionally cheaper than per-building shadow maps or GI. Terrain, water, road and rail remain separate infrastructure passes so their silhouettes and selection states are not hidden by building materials.

Visual variation is derived from stable instance IDs and is not simulation state. It therefore survives save/load and does not affect simulation determinism.

Window emissive state uses the same principle: `evaluate_window_lighting()` combines a stable building ID, land-use pattern and normalized day phase. Residential, office, commercial and industrial schedules have different day/night tendencies without simulating individual rooms or storing per-window state.
