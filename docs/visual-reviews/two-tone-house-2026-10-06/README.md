# Two Tone Townhouse — Japanese reference house

Target: built-in growable index **44**, `Two Tone Townhouse`. Original lot 4.6 × 7.4 m and stable catalogue UUID retained. This is a modern narrow-lot house study; it does not change the game's era availability rules or other house designs.

## Research translated into the model

| Element | Reference | Applied interpretation |
| --- | --- | --- |
| Fine mineral siding | [Nichiha flat finishes](https://www.nichiha.co.jp/general/new/), [large-wall construction](https://www.nichiha.co.jp/products/wall/okabe/), [KMEW Fierte](https://www.kmew.co.jp/release/pdf/kmew190227_03.pdf) | Original Sol-generated warm off-white and charcoal basecolor, nominal 1.82 m repeat. The square UV area is not a claim about a commercial board's dimensions. |
| Standing-seam roof | [Koike 立平333](https://www.koike-s.jp/roof/tatehira-333/) | Thin coated steel roof and 333 mm seams running down the slope. Attic infill uses wall siding, not industrial roof corrugations. |
| Roof edge and rainwater | [Tanita residential detailing resources](https://www.tanita-hw.co.jp/housing/), [mono-pitch high-edge detail](https://www.tanita-hw.co.jp/productcategory/pc06_01_02/) | Low-side open gutter, outlet, offset, clipped downpipe and ground shoe. High edge has flashing rather than a second disconnected downpipe. |
| Sashes | [YKK AP APW330 exterior colors](https://www.ykkap.co.jp/business/products/window/apw330/variation) | Restrained metallic grey frames; existing recessed glazing retained; heavy projecting sills reduced; ground-floor shutter box and guides. This is not a branded product replica. |
| Entrance leaf | Official YKK AP sources in the door texture's prompt sidecar | Fine low-saturation printed woodgrain restricted to the door; full-height orange timber strip removed. |
| Water heater | [Rinnai RUX-A2016W(A)-E](https://rkids.rinnai.jp/rinbiz/cgi-bin/itemDetail.cgi?pid=23-8051) | 530 × 350 × 170 mm reference proportions, exhaust slot and connected service pipes. |
| Condenser | [Daikin placement guidance](https://www.ac.daikin.co.jp/customercenter/useful/ra_check/main) | Moved away from the close side boundary to the rear, fan facing outward, supported on two blocks. This is a game asset, not a certified installation design. |
| Foundation and entrance | Model construction coherence | Separate neutral concrete plinth, cladding starts above it, drip edges, door threshold at 420 mm, two solid supported steps. |
| Postbox | Functional cleanup | Removed the second wall box; one muted mailbox with contrasting slot, intercom and nameplate on a single post. |

## Production assets

Sol (`gpt-6.1-sol`) used built-in ImageGen for three original RGB PNGs, each 1254 × 1254. No CLI image-generation fallback was used. Exact prompts and provenance are beside each image in `assets_source/textures/buildings/`:

- `japan_house_refine_siding_warmwhite_v01.png` — 1.82 m repeat, manifest ID 122.
- `japan_house_refine_siding_charcoal_v01.png` — 1.82 m repeat, manifest ID 123.
- `japan_house_refine_door_oak_v01.png` — 1 m repeat, manifest ID 124.

Existing texture IDs were not replaced. The new materials are assigned only to this reference house. Generated basecolors have subtle local relief shading; no strong normal map was derived from them. Repetition was inspected in actual game renders.

## Reproduce

From PowerShell 7 in the repository:

```powershell
& scripts/capture_reference_house.ps1 -Stage final
tools/visual_review/check.bat -i out/visual_review/house_refine/final/front-eye.png -t real_like_japan --text
```

The capture script builds **web-ui-release** unless `-SkipBuild` is explicitly supplied after a successful build. It captures index 44 from front/rear and roof/street angles plus detail close-ups into PNGs, using an isolated application profile. `-DetailsOnly` captures just the close-ups. `--quality-house-eye` pins the diagnostic camera target instead of letting ground-following change the composition. `--quality-house-equipment` provides a low viewpoint of the rear condenser's supports. These flags have no effect on ordinary play cameras.

The review client's input limit is 18 MiB after Base64 encoding. For multi-view reviews, JPEG copies can be used to reduce transport size; full-resolution PNGs remain the visual evidence. Review results are advisory observations, not objective realism scores.

## Iteration record

1. Original screenshot: review identified duplicate red boxes, unclear rainwater route and unsupported-looking outdoor equipment.
2. First replacement: roof/wall separation, restrained palette, door finish and equipment relocation. Review recognized cleaner roof and facade but could not see back-side equipment. Very thin horizontal modelled joints shimmered in the game render and were removed.
3. Front/back close-ups: confirmed service equipment and rainwater connections; repaired the support under the upper entrance step. Corrected the capture camera so the complete roof remains in frame.
4. Four-view review recognized natural proportions, foundation, gutter and gate-post placement. Its remaining medium concern was the open-ended condenser pipe cover; added a weatherproof inlet that joins the cover to the rear wall.
5. A subsequent review could not resolve the existing support blocks and drain shoe from the whole-house view. Equipment close-ups confirmed their geometry; the support blocks were given a lighter plastic finish for readability. Drain shoe and stormwater cover were retained rather than duplicating existing drainage parts.
6. The final low-priority observations prompted continuous charcoal lower siding and storey flashing around the rear elevation, plus 160 mm raised support blocks under the condenser. This avoids explaining the rear as an unrequested cost-saving finish variation.
7. Added explicit foundation-entry elbows to the heater pipes, brought the gas pipe to ground level and overlapped the drain shoe with the stormwater cover. A dedicated low equipment view distinguishes actual missing supports from shadows in the overview camera.

## Final evaluation

The final four-view `real_like_japan` review returned **「気になる箇所なし」** with no reported issues (request `c01d297b-5b67-4769-b1d5-1f2e01a47ca4`). It recognized coherent roof sheet metal, siding joints, flashing, gutter, gate post and condenser supports. [Full response](final-review.json). This is an image-based advisory result, not a certification. The reviewer retained uncertainty about equipment outside the supplied angles and recommended checking street/neighbour scale and contact shadows in a populated scene. That full neighbourhood check and full-city performance benchmarking remain outside this single-house verification.

## Verification

- Mandatory `web-ui-release` build and staged Web UI verification.
- Targeted CTest: asset preview, building detail, building base, Kansa building rebuild, staged building geometry. Checks include lot bounds, clear window openings and exact composition of compact/detail meshes.
- The detailed house is **2,678 triangles** (2,666 before the night lamp refinement). This is a geometry measurement, not a claim about city-wide FPS; a full-city performance benchmark was not run for this one-house change.
- Generic asset gallery captures now write PNG. Existing rail, facility, shop and contact-sheet consumers were updated; readers still accept older BMP captures where appropriate.

Final image set: `out/visual_review/house_refine/final-v8/` (`front-eye.png`, `rear-eye.png`, `front-roof.png`, `rear-roof.png`, `front-detail.png`, `rear-detail.png`, `rear-equipment.png`). Final review: `out/visual_review/house_refine/final-v8-review.json`.

Build and test evidence are saved under `out/visual_review/house_refine/`, including `build-v8.log`, `build-v8-camera.log` and `tests-v8.log`.

Detailed runs, failed requests, build logs and test logs are preserved under `out/visual_review/house_refine/`. Geometry and materials are built by `engine/assets/two_tone_house_refinement.h`; tiny service fittings and seams use the existing streamed `Domestic` detail path.

## Render evidence

Before:

![Before](before.png)

Final front:

![Final front](front-eye.png)

Rear services:

![Rear services](rear-detail.png)

Condenser supports:

![Condenser supports](rear-equipment.png)

## Night inspection — 21:00

Captured the existing release build at an explicit hour of 21; the capture manifests confirm the time. No house materials or lighting were changed in this inspection. Reproduce with `& scripts/capture_reference_house.ps1 -Stage night-21 -Hour 21 -SkipBuild` after a successful release build.

![Night at 21:00](night-21.png)

The separate [night review](night-21-review.json) returned needs-attention: the entrance/porch is dark and illuminated windows contribute little visible spill onto surrounding surfaces. It also noted the unlit upstairs side windows, but explicitly allowed a plausible room-use explanation; differing window states alone are not a defect. The repeated bright marks inside the windows are also visually noticeable. These remain nighttime rendering/design opportunities; the earlier no-issues result applies to the daytime views only.

## Night refinement

The 21:00 inspection above is the **before** state. The new night implementation adds an emissive recessed porch fitting and bounded warm diffuse illumination on the door, steps and adjacent lot surfaces. The lighting reference is Panasonic's [2700 K weather-resistant porch downlight](https://www2.panasonic.biz/jp/catalog/lighting/products/detail/shouhin.php?at=kigustyle&ct=zentai&id=S00078537); RGB and intensity are artistic approximations rather than calibrated photometry.

Night windows retain the existing daytime glazing, but replace repeated bright bulb photographs with soft fabric folds, room-dependent tint and vertical falloff. Opening identities and building patterns drive stable evening/morning occupancy; windows become dark late at night while the exterior porch lamp remains lit. Window spill uses the same occupancy function, so an unlit room does not create a light halo.

Only the reference-house mesh opts into this field. Local metre coordinates are packed into the existing profile word with a distinct signature; the vertex shader decodes and clears that word before ordinary shading, preserving placement and scale. The house does not enter street-lamp collection. This adds one small lamp face, no additional draw calls or dynamic light list; the shader evaluates the porch and nearest window only. It is bounded analytical diffuse illumination, not ray-traced global illumination or a shadow-casting point light. Occlusion is approximated by the house envelope and downlight direction. No claim about full-city FPS is made.

Iterations removed an excessive first-pass halo, softened room exposure, and extended the porch illumination to the gravel at the step edge. Daytime captures were compared with the accepted daytime asset: the final 1920×1080 view is pixel-identical. Checks also include 18:30 and 02:00 captures, coordinate recovery after rotation/scaling, exclusion from road lamp collection, and the existing five building/preview CTests.

The added HLSL include is explicitly listed in all `basic.hlsl` compilation dependencies. During iteration, v6 reproduced v5 byte-for-byte because this dependency had been omitted; both diagnostic runs are retained, and v7 is the first verified render with aperture-scaled spill. The CMake dependency fix ensures include-only lighting changes rebuild the runtime shaders.

Final night captures: `out/visual_review/house_refine/night-v8/`. Build evidence: `night-build-v8.log` (all runtime shaders regenerated; web-ui-release passed). Tests: `night-tests-final.log` (5/5). Time variants: `night-final-hour-12`, `night-final-hour-18-5`, `night-final-hour-2`.

![Final 21:00](night-final-front-eye.png)

![Porch and window detail](night-final-front-detail.png)

Final nighttime `real_like_japan` result: **「気になる箇所なし」** (request `ad3d889f-0c9c-42c7-898f-5d96ebb64230`). [Complete final night review](night-final-review.json). The final refinement suppresses planar glow around small side windows while allowing weak light on upward-facing sill, gravel, planting and equipment surfaces. The evaluator found the porch light, diffused curtains, room occupancy and ground response natural; neighbouring houses and street lighting remain unverified in this isolated fixture.

![18:30](night-hour-18-5.png)

![02:00](night-hour-2.png)

Reproduce the night view after a release build:

```powershell
& scripts/capture_reference_house.ps1 -Stage night-check -Hour 21 -Views front-eye,rear-eye,front-detail,rear-detail -SkipBuild
tools/visual_review/check.bat -i out/visual_review/house_refine/night-check/front-eye.png out/visual_review/house_refine/night-check/rear-eye.png -t real_like_japan --text
```
