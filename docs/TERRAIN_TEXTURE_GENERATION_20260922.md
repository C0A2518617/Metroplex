# Terrain texture candidates — 2026-09-22

Generator: OpenAI built-in image generation tool, one call per accepted albedo asset. The five accepted source PNGs are under `assets_source/textures/roads/`, 1254×1254 RGB/RGBA source size. Existing meadow and shore remain unchanged. Images represent diffuse color concepts only. No physical normal, height, roughness, or AO maps were accepted; deriving height directly from color would incorrectly turn mineral color into relief.

An image edit of the rock albedo produced `terrain_rock_weathered_01_height_candidate.png` (source artifact `exec-66ce4635-16f3-4c4d-aca8-0d3e5fcc7458.png`). Prompt: "Edit the provided rock albedo image into its paired ART-DIRECTED HEIGHT DATA MAP for a game material. This is a precise geometry-preserving edit, not a new rock texture. Output a square grayscale image registered pixel-for-pixel to the input: keep the exact outlines, positions, widths and shapes of every slab, crevice, chip and fracture. Cracks and gaps are low/dark; intact slab faces are high/light mid-gray; tiny chips and protrusions slightly higher. Use smooth physically plausible elevation transitions on faces, with modest relief; no directional illumination, cast shadows, highlights, color, text, normals or material pigments. Mineral dark/light color mottling from the input must NOT become false pits or bumps. The grayscale values encode relative surface height linearly, not perceived brightness. Preserve framing and all edge structure exactly." Visual review shows meaningful slab/crevice geometry drift despite the prompt. This is **not approved as a pixel-aligned height map** and should not be connected to the renderer. It is an art-directed grayscale reference only, not a physical scan.

| Asset | Ground square | Source artifact under `C:\Users\toru3700X\.codex\generated_images\01a0c7f7-5462-7d83-ba1d-53765b51f753\` | Linear RGB mean | Opposite-edge mean absolute sRGB difference (top/bottom, left/right) |
|---|---:|---|---|---|
| `terrain_rock_weathered_01.png` | 6 m | `exec-9a69c15f-eb86-47e5-8343-d8302639a899.png` | (0.217, 0.182, 0.145) | (0.081, 0.089) |
| `terrain_dry_grass_01.png` | 3 m | `exec-5dd70a26-0a9c-47c4-87be-32a81b2dfa20.png` | (0.235, 0.181, 0.105) | (0.099, 0.103) |
| `terrain_soil_hillside_01.png` | 3 m | `exec-881a64e2-cccc-4543-bafb-c8b8f87a1c2a.png` | (0.188, 0.150, 0.114) | (0.081, 0.079) |
| `terrain_forest_floor_01.png` | 3 m | `exec-5b9439fb-f473-470d-8b65-86f5f7e7bcaa.png` | (0.106, 0.067, 0.043) | (0.081, 0.087) |
| `terrain_scree_angular_01.png` | 3 m | `exec-dda18682-2a38-445f-82e7-66cb6e436f60.png` | (0.202, 0.175, 0.151) | (0.118, 0.114) |

The edge metric is the mean absolute channel difference between the first and last row/column, normalized to 0–1. It is not a seam visibility test. Scree has the largest measured edge difference. The raw images were not accepted for direct repeated tiling: runtime integration uses the interior-patch blending described below. The forest-floor source is deliberately darker than the soil; its runtime diffuse colour mixes olive undergrowth with the litter detail so wooded hills do not become broad brown patches. See the implementation report for actual captures, measured frame times, and remaining limitations.

Runtime integration samples smoothly blended, rotated interior patches instead of wrapping the imperfect source borders. Rock/scree use triplanar projection. The rejected height candidate is stored only in `out/terrain-material-rejected-20260922/`, outside packaged assets. See `docs/TERRAIN_MATERIAL_INTEGRATION_20260922.md` for the procedural structural relief and final screenshot report for actual GPU acceptance.

## Final prompts

### Weathered rock

```text
Use case: stylized-concept
Asset type: seamless tileable diffuse/base-color terrain texture for Metroplex
Primary request: weathered exposed bedrock of a temperate Japanese mountain, entire square represents 6 metres by 6 metres
Subject: contiguous gray-brown stone substrate with fractured slabs, fine branching cracks, subtle mineral and weathering variations; occasional small chips integrated into rock, no separate boulders
Style/medium: photorealistic true top-down orthographic material scan, albedo only
Composition/framing: continuous surface edge-to-edge, naturally irregular nondirectional structure, no focal point, visually seamless four-edge tiling
Lighting/mood: uniform neutral overcast, flat shadowless illumination
Color palette: muted gray-taupe, cool gray, restrained warm brown, low saturation; compatible with Japanese meadow and river alluvium
Materials/textures: believable fracture scale from centimetres to under 1 metre within 6m tile, rock must remain readable at city camera distance
Constraints: no horizon, perspective, border, text, watermark, baked highlights, dark cast shadows, ambient occlusion, normal-map colors, grass, shrubs, river pebbles, giant hero rocks, regular grid or obvious repeating motifs
```

### Dry grass

```text
Use case: stylized-concept
Asset type: seamless tileable diffuse/base-color terrain texture for Metroplex
Primary request: dry sparse temperate Japanese hillside grass and exposed earth, exact 3 metres by 3 metres square ground area
Subject: short straw-colored dead grass tufts and sparse muted living olive grass mixed with visible compact gray-brown soil; about half ground visible
Style/medium: photorealistic true top-down orthographic material scan, albedo only
Composition/framing: evenly distributed naturally irregular tiny growth, no focal clump, no directional sweep, visually seamless on all four edges
Lighting/mood: uniform flat neutral overcast, shadowless
Color palette: subdued dusty khaki, straw olive, gray brown; compatible with Metroplex lowland meadow
Materials/textures: grass blades 2-8 cm long at physically honest scale, fine soil granules, no oversized stems
Constraints: no horizon, perspective, border, text, watermark, baked shadow, AO, specular highlights, normal-map colors, flowers, paths, large plants, stones, tangled pale networks, repeating stripes
```

### Soil

```text
Use case: stylized-concept
Asset type: seamless tileable diffuse/base-color terrain texture for Metroplex
Primary request: exposed temperate Japanese hillside soil, exact 3 metres by 3 metres square ground area
Subject: compact granular gray-brown earth, fine mineral grains, small angular grit and sparse tiny pebbles under 3 cm, subtle irregular soil color variation
Style/medium: photorealistic true top-down orthographic material scan, albedo only
Composition/framing: homogeneous natural continuous surface edge-to-edge, random nondirectional texture, no focal point, visually seamless four-edge tiling
Lighting/mood: uniform neutral overcast, flat shadowless illumination
Color palette: restrained brown-gray and muted umber, mildly cool mineral flecks; compatible with Japanese weathered bedrock and meadow
Materials/textures: physically credible fine grain at 3m square scale; no large clods or oversized gravel
Constraints: no horizon, perspective, border, text, watermark, baked shadow, AO, specular highlights, normal-map colors, grass clumps, flowers, roots, paths, footprints, tire marks, regular repeating pattern
```

### Forest floor

```text
Use case: stylized-concept
Asset type: seamless tileable diffuse/base-color terrain texture for Metroplex
Primary request: temperate Japanese broadleaf woodland floor, exact 3 metres by 3 metres square ground area
Subject: dark brown humus and small matte decaying leaves, sparse very short twig fragments and small patches of bare mineral soil; no standing plants
Style/medium: photorealistic true top-down orthographic material scan, albedo only
Composition/framing: continuous edge-to-edge natural nondirectional distribution, no focal element, visually seamless on four edges
Lighting/mood: uniform neutral overcast illumination, flat shadowless
Color palette: restrained deep umber, gray brown, muted olive leaf fragments; readable but not near-black, compatible with the meadow and soil assets
Materials/textures: leaves physically small at 3m square scale, fine litter texture rather than oversized recognizable giant leaves
Constraints: no horizon, perspective, border, text, watermark, baked canopy shadows, AO, specular highlights, normal-map colors, moss carpet, giant roots, mushrooms, flowers, large branches, obvious repeating motif
```

### Scree

```text
Use case: stylized-concept
Asset type: seamless tileable diffuse/base-color terrain texture for Metroplex
Primary request: angular scree and colluvium below weathered bedrock on a temperate Japanese mountain, exact 3 metres by 3 metres square ground area
Subject: numerous small sharp fractured gray-taupe rock shards and gravel, mixed with fine gray-brown soil; angular slope debris, distinctly unlike rounded river stones
Style/medium: photorealistic true top-down orthographic material scan, albedo only
Composition/framing: natural irregular continuous surface edge-to-edge; nondirectional scatter, no focal boulder, visually seamless four-edge tiling
Lighting/mood: flat neutral overcast illumination, shadowless
Color palette: muted gray-brown stone and earth matching weathered bedrock, low saturation
Materials/textures: varied fragments mostly 1-10 cm with few up to 15 cm at physically honest 3m square scale
Constraints: no horizon, perspective, border, text, watermark, baked cast shadows, ambient occlusion, specular highlights, normal-map colors, rounded pebbles, vegetation, giant rocks, repeating motifs
```
