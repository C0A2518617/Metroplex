# Minamo source-to-render typography check — 2026-10-14

This review follows up the premultiplied-alpha correction in
`mac-building-viewer-minamo-alpha-fix-2026-10-14`. It checks the remaining
thin or outline-like appearance without changing production geometry,
textures, cameras, or the renderer.

## Result

The remaining appearance at the 1920x1080 whole-building camera is a
screen-resolution limit, not missing source fill, depth fighting, shadow-map
self-shadowing, or an alpha/colour-space regression. No further renderer
change was retained.

- `MINAMO FASHION MALL`, `みなもファッション館`, `Cafe`, and `SHOES` all
  contain large fully opaque interiors in their production alpha atlases.
- The fixed 3840x2160 capture resolves the same filled strokes without holes;
  it changes screen sampling only and leaves the production camera, mesh, UVs,
  material flags, texture data, and light unchanged.
- `commercial_minamo_floor_guide_v1.png` is completely opaque: 1,573,538 of
  1,573,538 pixels have alpha 255. Its small internal labels are baked into
  the source image and are only a few output pixels tall in a 1080p
  whole-building capture. The masked-alpha path cannot affect it.
- The identity plane is at z=8.640 m and the nearest fascia face at z=8.635 m.
  A diagnostic masked NDC depth offset changed **0 / 79,200** pixels in the
  1080p ground crop and **0 / 316,800** in the 4K ground crop, ruling out
  depth competition for these signs. The diagnostic was reverted.
- A second diagnostic disabled shadow reception only on masked decals. It
  likewise changed **0 pixels** in the identity/Cafe/SHOES crop at both
  resolutions, ruling out shadow-map self-shadowing there. It was reverted.

## Source alpha measurements

The counts below are from each exact atlas rectangle, before viewer scaling.

| Label | Source crop | Alpha 0 | Partial alpha | Alpha 255 |
|---|---:|---:|---:|---:|
| MINAMO FASHION MALL | 2000x129 | 140,365 | 34,170 | 83,465 |
| みなもファッション館 | 2000x187 | 272,715 | 28,233 | 73,052 |
| Cafe | 720x267 | 112,185 | 16,594 | 63,461 |
| SHOES | 720x169 | 64,626 | 12,974 | 44,080 |

In the 1:1 4K identity crop, non-background letter pixels have median output
luma 130.3 (10th/90th percentiles 125.7/151.3). The darker value than the
off-white source is expected from the authored material, studio light and ACES
tone map; the interior remains continuous rather than returning to fascia
colour. The renderer decodes the texture array as sRGB, shades in RGBA16Float
linear space, and performs one sRGB output conversion.

## Evidence

- `source-vs-render.png` — exact source crops and 1:1 4K rendered ground crop
  on one board.
- `source-alpha-crops.png` — exact production atlas rectangles composited on a
  neutral dark background to expose coverage.
- `floor-guide-source.png` — exact opaque production floor-directory image.
- `render-1080-ground-1x.png` and `render-4k-ground-1x.png` — identical fixed
  front-camera framing at two output resolutions.
- `render-1080-center-1x.png` and `render-close-center-1x.png` — normal and
  maximum supported close camera views of the hanging banner typography.

Reproduction commands (Apple M1 Pro, Metal):

```sh
python3 tools/mac_building_viewer/build.py
build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --view front --quality high --camera-scale 1 --width 1920 --height 1080 \
  --capture /tmp/minamo-front-1080.png
build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --view front --quality high --camera-scale 1 --width 3840 --height 2160 \
  --capture /tmp/minamo-front-4k.png
```

Measured capture wall/GPU times from this check were 785.642/7.848 ms for the
1920x1080 baseline and 875.014/44.539 ms for the 3840x2160 baseline. Timing is
reported as an observation from this machine, not a benchmark guarantee.
