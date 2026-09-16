# Visual Rendering Baseline

Metroplex keeps the low-poly/instanced renderer as the source of truth. Buildings are projected into resident chunk pages, grouped by asset/material/LOD batch, and rendered through the shared building texture array. The generalized catalog now exposes reusable shape, roof, facade and attachment families rather than one-off meshes.

The building shader applies a bounded directional + hemisphere lighting term and deterministic value/age/condition tint. A stable close-range directional shadow map covers terrain, roads, and instanced buildings; preset-dependent PCF filtering trades four, nine, or twenty-five comparison taps for Low, Medium, and High. Half-resolution SSAO then supplies small-scale contact shading without per-building shadow maps or GI. Terrain, water, road and rail remain separate infrastructure passes so their silhouettes and selection states are not hidden by building materials.

World color is accumulated in an HDR target and compressed through a filmic
tone map with light saturation shaping and output dithering. UI remains an SDR
overlay after this pass. This separation keeps text exact while allowing sun,
water highlights, and future emissive content to exceed the old direct-to-
backbuffer range without clipping early.

The renderer derives a continuous sun direction and light palette from the
24-hour simulation clock. Dawn and dusk use warm, low-angle light with long
shadows; noon uses a high neutral sun; night uses dark blue ambient/sky light,
emissive windows and road lamps, and no below-horizon directional shadow.

Visual variation is derived from stable instance IDs and is not simulation state. It therefore survives save/load and does not affect simulation determinism.

Window emissive state uses the same principle: `evaluate_window_lighting()` combines a stable building ID, land-use pattern and normalized day phase. Residential, office, commercial and industrial schedules have different day/night tendencies without simulating individual rooms or storing per-window state.
