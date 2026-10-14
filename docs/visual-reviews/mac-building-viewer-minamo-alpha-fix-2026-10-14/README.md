# Minamo premultiplied-alpha typography correction

This review uses the same production slot 46 revision 4 mesh, cameras, material
flags and source textures as the preceding product-quality pass. The building
asset was not remodeled and the typography PNGs were not edited.

## Root cause

The dedicated source atlases contain filled glyphs, not outline glyphs.
`commercial_minamo_banner_type_v2.png` has 189,497 fully opaque pixels and
86,770 partial-coverage pixels; `commercial_minamo_identity_v2.png` has 156,517
fully opaque and 62,403 partial-coverage pixels. Their filled regions are visible
in the source PNGs under `assets_source/textures/buildings/`.

The actual exported vertices use white vertex colour and the expected UV ranges.
The central typography plane is 17.5 mm in front of its banner artwork. The
ground identity plane is 5 mm in front of its backing. Both retain the same
glyph shape in front and oblique views, and Standard and High showed the same
failure, excluding texture-array resolution and depth-order instability as the
primary cause. Opaque depth rendering precedes centroid-sorted glazing, so the
central text remains intentionally dimmed and partially occluded by the real
glass, mullions and escalators.

Core Graphics expands alpha-bearing PNGs into premultiplied BGRA. The Metal
material pass previously treated those RGB values as straight colour and then
applied `SourceAlpha` blending again. At minified glyph edges this multiplied
coverage twice, collapsing filled strokes into dark fringes. The shader now
recovers straight colour after the biased mask sample, then applies the authored
cutoff/smooth coverage exactly once. This is an alpha representation fix, not a
sharpness adjustment.

The change is scoped to masked pixels. At 1:1, 6,305 of 403,000 pixels changed
in the front central crop, 4,984 of 286,000 in the ground-sign crop, and 3,094
of 384,400 in the oblique central crop. Maximum per-channel change was 44.

## Reviewed captures

All full captures are 1920x1080, exposure 1 and camera scale 1.

| File | Condition | SHA-256 |
| --- | --- | --- |
| `minamo-front-standard-before.png` | front, Standard, before | `60138db316d11c7907b30d76c4dcd63524ae1dc74dc26026864d73acacbe42cd` |
| `minamo-front-standard-after.png` | front, Standard, after | `4f5dc70a1efc0a373b34b959cab64a6ad5823aabac33726f52de6297893dd8e4` |
| `minamo-front-high-after.png` | front, High, after | `9734f5cb42e2489a5d1a028fd57fab048d999a64e4839bc647ce06b3a16039d6` |
| `minamo-oblique-standard-before.png` | oblique, Standard, before | `a38407e9233f81ea8218a001bd23f8d29dabbc47114876254145645817dce48f` |
| `minamo-oblique-standard-after.png` | oblique, Standard, after | `578233a200f949b8a8aa0cc14c53a13529a19b4971a4fba5d62b7386b7fd6780` |
| `minamo-oblique-high-after.png` | oblique, High, after | `a236945c6402d1b898ae67acda7a4e46efc864e5ce3139c009f6410a89093d0b` |
| `front-center-before-1x.png` | unscaled central-sign crop, before | `454c1bf027440e6dd1faed04d9ce41b0373531582bfee4e374bbb37d91fec1b0` |
| `front-center-after-1x.png` | unscaled central-sign crop, after | `1a43c38f18341f1aba3dbc45743da1409bec35c4c4ba9c6c43a17f753e99b975` |
| `front-ground-before-1x.png` | unscaled ground-sign crop, before | `793983e2250f9c5bf43d6fc6b1b295fb256977be588bccb67ff59445598d3df7` |
| `front-ground-after-1x.png` | unscaled ground-sign crop, after | `7b3a2bc7eca83ed5ab30badbaf39b221373449a5a7cccacb46d1fbcdd481fbd8` |

The after images were inspected at native resolution. `SPRING FASHION`,
`新生活フェア`, `MINAMO FASHION MALL` and `みなもファッション館` now retain
continuous filled coverage at both angles and in Standard and High. The remaining
thin stroke width follows the authored font and physical sign size. The central
text remains behind the authored atrium glazing and structure.
