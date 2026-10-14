# Native Metal building viewer: product-quality pass

These captures were produced on an Apple M1 Pro by the dedicated native Metal
viewer. They use the production revision 4 mesh, UV, texture, camera and material
flag exports. No building was remodeled for this review.

## Rendering contract

- Standard: 1024px texture-array layers, 4x MSAA, 2048px 3x3-PCF shadow map.
- High: 2048px texture-array layers, 4x MSAA, 4096px 3x3-PCF shadow map.
- Draft: 512px texture-array layers, 1x rasterization, 1024px shadow map.
- Linear RGBA16Float working target, one ACES-fitted transform, sRGB PNG output.
- Authored reflectivity, roughness, emission, alpha and texture flags drive a
  bounded GGX dielectric approximation. The export has no metallic channel, so
  this viewer does not guess one.
- Clear surfaces use authored tint/alpha plus a neutral studio reflection;
  transparent triangle centroids are sorted back-to-front for the fixed camera.

## Repeatable commands

From the repository root:

```sh
python3 tools/mac_building_viewer/build.py
python3 tools/mac_building_viewer/test.py \
  --viewer build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets

build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --view oblique --quality high --camera-scale 0.78 --exposure 1 \
  --width 1920 --height 1080 --capture /tmp/minamo-close.png
```

Omit `--capture` for the interactive orbit/zoom viewer. Keys `1` and `2` select
Minamo and Gojo. Drag orbits and the wheel zooms.

## Reviewed images

| Image | Fixed condition | SHA-256 |
| --- | --- | --- |
| `minamo-front-standard.png` | Near, front, Standard, exposure 1, camera scale 1 | `60138db316d11c7907b30d76c4dcd63524ae1dc74dc26026864d73acacbe42cd` |
| `minamo-oblique-standard.png` | Near, oblique, Standard, exposure 1, camera scale 1 | `a38407e9233f81ea8218a001bd23f8d29dabbc47114876254145645817dce48f` |
| `minamo-close-high.png` | Near, oblique, High, exposure 1, camera scale 0.78 | `a79b973fb9ad8a1d3355f0fb4129b0f0ae8418c69cb6011e895180a9268ec53b` |
| `gojo-front-standard.png` | Near, front, Standard, exposure 1, camera scale 1 | `2147be85d68b4ca5b922bff190532914dfa251fa5a6002239100f43f01de034f` |
| `gojo-oblique-standard.png` | Near, oblique, Standard, exposure 1, camera scale 1 | `c74cc9b2b03e749b0fffa2ac1ab9d49de1ded7b35db937a571cc9214f961b02c` |
| `gojo-close-high.png` | Near, oblique, High, exposure 1, camera scale 0.78 | `2cb7b43de72e4b63313602976544ef4ed41c9c5bb587dd3f450f95eca15e0dcb` |
| `minamo-compact-standard.png` | Compact, oblique, Standard, exposure 1 | `ee5683577ea595f62aeec384b921146a24c3ebb8f6b4281bce4d17928cdce108` |
| `gojo-far-draft.png` | Far, oblique, Draft, exposure 1 | `a1f2db85d6bc7173fd1f9071a49ea0b18cc0b0ab2c1fdbdeebb85600c87fdadc` |

Visual inspection at original resolution confirmed readable masks/signage, stable
UV orientation, preserved glass/interior silhouettes, grounded contact shadows,
and no obvious highlight clipping. Additional unpublished fixed captures at
exposure 0.7 (Minamo) and 1.3 (Gojo) were inspected for shadow and highlight
headroom. Compact and Far retain the intentional production LOD simplification.

## Measured timing

For a 1920x1080 Near/oblique Standard capture, four independent process runs
were made per building; the first was discarded and the median of the next three
is reported. Minamo measured 8.347 ms Metal command-buffer GPU time and 613.019
ms end-to-end capture wall time. Gojo measured 6.485 ms GPU time and 347.013 ms
wall time. Wall time includes process/device setup, asset parsing, atlas creation,
runtime shader compilation, readback and PNG encoding; it is not frame time.

## Known limits

This is a scoped building viewer, not DX12 parity: there is no IBL/cubemap,
reflection probe, SSAO, TAA, bloom, atmosphere, city context or wear/interior
shader port. Transparency is centroid-sorted rather than order-independent.
A third production building was investigated, but its existing export process
wrote meshes and then crashed during teardown before texture/contract staging;
that incomplete asset is not advertised as supported.
