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
```

The exporter selects the current built-in catalog revision (Minamo slot 46
revision 4 and Gojo slot 45 revision 4). Required LFS images must exist in the
local LFS object cache. Pointer files are never rendered. All referenced real
textures and the manifest are copied into each generated asset directory, so
the JSON/mesh/camera/texture contract contains only relative paths and can be
moved independently of the repository or consumed by another graphics backend.

## Build and capture

```sh
python3 tools/mac_building_viewer/build.py
build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --capture out/mac-building-viewer/minamo-oblique.png --view oblique \
  --width 960 --height 540
```

Launch the interactive viewer by omitting `--capture`. Drag to orbit, use the
mouse wheel to zoom, press `1` for Minamo and `2` for Gojo. `--lod` selects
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
glyphs survive oblique minification. Clear glazing triangles are sorted
back-to-front for each camera. A 2048px directional shadow map with 3x3 PCF
adds contact, canopy and rooftop-equipment shadows; alpha-masked surfaces are
also cut out in that shadow pass.
It does not reproduce DX12 wear/interior shaders, TAA, atmosphere, city context,
reflection treatment or post-processing. Intersecting transparent triangles
remain an approximation even after centroid sorting. Linux/Vulkan has not been
implemented or tested; the exported viewer contract is deliberately
backend-neutral for a later backend.
