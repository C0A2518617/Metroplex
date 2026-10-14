# Native Metal Minamo rendering iteration

> Superseded for alpha-masked typography: the later
> `mac-building-viewer-minamo-alpha-fix-2026-10-14` review found and corrected
> premultiplied colour being blended as straight alpha. The files here remain
> unchanged as before/after evidence for the earlier shadow and mask-filter pass.

All captures use the same production Minamo slot 46 revision 4 Near mesh,
unchanged production camera direction, bounds-based 8% framing, and 1920 x 1080
output on an Apple M1 Pro. The `before` and `after` pairs therefore compare the
renderer rather than remodeled geometry or a changed camera.

| Capture | CPU wall time | SHA-256 |
| --- | ---: | --- |
| Minamo front before | 492.725 ms | `bb12a686613822de2ce7e8e6466d1868a96bd48f46f14ab60eb61dfc148d8fb1` |
| Minamo oblique before | 422.204 ms | `b0cf6bcf7572eeb7c654e2e6436772d84472e75762532719041c688ddaa9d246` |
| Minamo front after | 816.572 ms | `d00f23338c32af3c41c581ada42eefbb0986d7651b77695f44023929714fdfeb` |
| Minamo oblique after | 423.820 ms | `5010215d6182123cf5d5788033d4b41c57d2f3ae487123a7b812eaa9c165846a` |
| Gojo oblique regression | 257.986 ms | `441fa431b8f58e2369929eb1a0918df6706a18c05b9304a4a519771b6094a9aa` |

`capture_ms` is CPU wall time from Metal device creation through asset parsing,
image upload, runtime shader compilation, command completion, readback, and PNG
write. It is not GPU frame time. The first capture after a build can be slower
because runtime shader and driver caches are cold.

## Findings and changes

The two central hanging banners use a masked 1024 x 2048 typography atlas with
an authored 0.5 alpha cutoff. Automatically generated lower mip levels reduce
the coverage of thin Japanese and Latin strokes. Applying that unchanged cutoff
made the oblique banner resemble disconnected decoration. The corrected shader
samples masked textures one mip level sharper and smooths the authored cutoff
over the pixel derivative. Opaque textured surfaces retain ordinary mip
filtering, and the production texture, UVs, color, and geometry are unchanged.

Clear glazing remains in a depth-read/no-write pass but its triangles are now
sorted back-to-front for the active camera. The final images preserve the
atrium banners and stairs through the glazing without order-dependent pane
overdraw.

A 2048 px directional shadow map with 3 x 3 percentage-closer filtering lowers
the previously self-lit appearance of white interior floors and supplies real
contact, canopy, rooftop-equipment, and ground shadows. The shadow pass applies
the same alpha-mask cutouts, so signage does not cast rectangular silhouettes.
This is a focused Metal viewer approximation, not a claim of DX12 parity.

## Visual inspection

The final front and oblique files were opened at native resolution. The central
`SPRING FASHION` and `新生活フェア` strokes remain continuous at both angles;
the atrium glazing no longer reads as an empty opening; white interior floors
are subordinate to merchandise and room walls; and roof plant, canopies,
planters, bicycles, and the building footprint cast visible shadows. The Gojo
regression retains correctly oriented, readable Japanese signs and its roof and
side-wall materials.

Remaining limitations are the flat-color background, approximate non-PBR glass,
no reflections or atmospheric post-processing, and centroid rather than
per-pixel sorting for intersecting transparent triangles.
