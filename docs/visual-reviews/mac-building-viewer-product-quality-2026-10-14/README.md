# Native Metal building viewer: product-quality pass

> The Minamo images in this directory precede the subsequent premultiplied-alpha
> correction. Use `../mac-building-viewer-minamo-alpha-fix-2026-10-14/` for the
> current Minamo Standard/High typography acceptance images.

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
python3 tools/scripts/test_building_capture_export.py \
  --exporter build/mac-capture/bin/metroplex_building_capture_export \
  --assets-root assets_source

build/mac-building-viewer/metroplex_building_viewer \
  --assets-root out/mac-building-viewer/assets --building minamo --lod near \
  --view oblique --quality high --camera-scale 0.78 --exposure 1 \
  --width 1920 --height 1080 --capture /tmp/minamo-close.png
```

Omit `--capture` for the interactive orbit/zoom viewer. Keys `1`, `2` and `3`
select Minamo, Gojo and Shirakabe. Drag orbits and the wheel zooms.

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
| `shirakabe-front-standard.png` | Near, front, Standard, exposure 1, camera scale 1 | `ab6e4f2edee835a3c783f83619edb2f4c8566ea601ed1ac3eccb6f23abb738a5` |
| `shirakabe-oblique-standard.png` | Near, oblique, Standard, exposure 1, camera scale 1 | `644c9745a65526e2aae2f2a378ebb2e47171e324b01f5d31dc768849d2617eec` |
| `shirakabe-close-high.png` | Near, oblique, High, exposure 1, camera scale 0.78 | `28a18e4679b7d4a7a486f0f29df03ddbe311b35d7c8961d98a1201ee47f23ce3` |
| `shirakabe-compact-standard.png` | Compact, oblique, Standard, exposure 1 | `676dbc85d208faa916ef71026bae67a812ef7dc821805d2cfca5553c52daa135` |
| `shirakabe-far-draft.png` | Far, oblique, Draft, exposure 1 | `3b372157817628a96b5f0d728c97431d50091e099d87ca7688a14255c6266e9b` |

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
wall time. Shirakabe measured 8.413 ms GPU time and 328.118 ms wall time. Metal's
`GPUStartTime`/`GPUEndTime` span the viewer's single capture command buffer:
shadow pass, HDR background/opaque/transparent scene passes, MSAA resolve and
tone-map pass. They exclude texture decode/upload and its separate mip-generation
command buffer, pipeline compilation, readback and PNG encoding. Wall time includes
process/device setup, asset parsing, atlas creation, runtime shader compilation,
all GPU work, readback and PNG encoding; it is not interactive frame time.

## Exporter crash regression

Shirakabe originally wrote every mesh and then exited 139. Batch LLDB reproduced
an `EXC_BAD_ACCESS` while writing `appearance=`: the asset intentionally has no
appearance variants, `select_asset_appearance()` correctly returned null, and
the capture-only exporter unconditionally dereferenced it. The exporter now
records `appearance=base`. The regression test requires a real zero exit code,
all three non-empty LOD meshes, a production document and the base-appearance
metadata; it does not accept partial output as success.

## Known limits

This is a scoped building viewer, not DX12 parity: there is no IBL/cubemap,
reflection probe, SSAO, TAA, bloom, atmosphere, city context or wear/interior
shader port. Transparency is centroid-sorted rather than order-independent.
Three production buildings are supported by the reviewed pipeline. Additional
catalog entries still require an explicit portable camera contract before they
are advertised by the capture helper.
