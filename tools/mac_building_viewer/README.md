# Native Mac building viewer

Dependency-free Apple Metal previewer for actual Metroplex production building
meshes, UVs and textures. It is a focused asset-review tool, not a macOS game
port and not Windows/DX12 visual acceptance.

## Prepare production assets

From the repository root:

```sh
python3 tools/scripts/capture_building.py --building minamo \
  --output out/mac-building-viewer/assets/minamo --lod near,compact,far
python3 tools/scripts/capture_building.py --building gojo \
  --output out/mac-building-viewer/assets/gojo --lod near,compact,far
python3 tools/scripts/capture_building.py --building shirakabe \
  --output out/mac-building-viewer/assets/shirakabe --lod near,compact,far
```

The exporter selects the current built-in catalog revision (Minamo slot 46
revision 4, Gojo slot 45 revision 4 and Shirakabe slot 0 revision 2). Required
LFS images must exist in the local LFS object cache. Pointer files are never
rendered. All referenced real
textures and the manifest are copied into each generated asset directory, so
the JSON/mesh/camera/texture contract contains only relative paths and can be
moved independently of the repository or consumed by another graphics backend.

## Build and capture

```sh
python3 tools/mac_building_viewer/build.py
build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --capture out/mac-building-viewer/minamo-oblique.png --view oblique \
  --width 960 --height 540 --quality standard --exposure 1
```

Launch the interactive viewer by omitting `--capture`. Drag to orbit, use the
mouse wheel to zoom, and press `1`, `2` or `3` for Minamo, Gojo or Shirakabe.
`--lod` selects
`near`, `compact` or `far` at startup.

Run the loader error checks and repeatable Metal captures with:

```sh
python3 tools/mac_building_viewer/test.py \
  --viewer build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets
```

The renderer converts the production left-handed asset/camera contract to
Metal's right-handed view consistently, rather than mirroring only bitmap UVs.
It uses the default Apple Metal device, flat production triangle normals, one
directional light, an sRGB mipmapped 512px texture array, authored vertex
colour, alpha masks, a separate depth-read/no-write clear-glazing pass,
daytime authored emission, bounds-based camera fitting and 4x MSAA. Masked
lettering uses a one-level mip bias plus derivative-smoothed coverage so thin
glyphs survive oblique minification. Alpha-bearing PNGs decoded by Core Graphics
arrive as premultiplied BGRA; masked texture colour is converted back to straight
colour before source-alpha coverage is applied, preventing thin glyph coverage
from being multiplied twice. Clear glazing triangles are sorted
back-to-front for each camera. A 2048px directional shadow map with 3x3 PCF
adds contact, canopy and rooftop-equipment shadows; alpha-masked surfaces are
also cut out in that shadow pass.

Lighting and transparent composition are performed in an RGBA16Float linear
target, followed by a single ACES-fitted tone-map pass into the sRGB drawable or
PNG. The material shader consumes the production reflectivity and roughness
bytes with a bounded GGX dielectric response and a deterministic neutral studio
environment. The current asset contract does not carry a metallic channel, so
the viewer does not infer one from colour or building identity. Clear glass uses
the authored roughness, reflectivity, tint and alpha with a documented neutral
studio-reflection fallback rather than a building-specific cubemap.

`--quality draft` selects 1x rasterization, a 1024px shadow map, and a 512px
texture array; `--quality standard` (the default) selects 4x MSAA, 2048px
shadows, and a 1024px texture array; and `--quality high` retains 4x MSAA with
4096px shadows and a 2048px texture array. `--exposure` accepts
0.25 through 4.0 and defaults to 1.0, allowing repeatable comparisons without
changing the authored materials or light direction. `--camera-scale` accepts
0.65 through 2.0 and deterministically moves the fixed capture camera toward or
away from its fitted position; 1.0 frames the complete building and values below
1.0 produce close-ups. Capture output reports CPU wall time and Metal
command-buffer GPU time separately.
It does not reproduce DX12 wear/interior shaders, TAA, atmosphere, city context,
reflection probes, bloom or other post-effects. Intersecting transparent
triangles remain an approximation even after centroid sorting. Linux/Vulkan has not been
implemented or tested; the exported viewer contract is deliberately
backend-neutral for a later backend.
