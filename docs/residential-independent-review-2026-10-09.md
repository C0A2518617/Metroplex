# Independent residential rebuild review — 2026-10-09

Scope: IDs 5, 6, 7, 30, 31, 40, 55, 61, 62, 63, 64, 65 and 80. Independent reviewer, with no production edits or builds. The designs are original concepts; no comparison with an external photograph is claimed. Review follows `make_building.md` and distinguishes visual judgement from actual circulation defects.

## Evidence inspected

- `out/residential-rebuild/medium-only/medium_residences_contact.png`: six medium residences, oblique and elevation views.
- `out/residential-rebuild/urban-only/urban_residences_contact.jpg`: all seven daytime views of four urban residences.
- Individual medium images: 40 three-quarter, 55 rear, 61 front, 62 street, 63 roof.
- Individual urban image: 31 roof.
- Native DX12 images: 5 three-quarter, 6 right, 7 night, under `out/visual-reviews/residential-rebuilds/dx12`.
- Court probe images: 64 three-quarter and rear; 65 three-quarter, under `out/court_residences_probe`. These depict the initial court implementation, before circulation corrections requested below.
- Production source: all three residence generators and headers, `residential_rebuilds.h`, `photo_building_sites.h`, catalog replacement/archive paths in `growable_buildings.cpp`, direct placement in `direct_construction.h`, and parcel validation.
- Existing canonical `house-*-metrics.txt` and `review.log`; existing medium route-check source and urban headroom results. These are existing run results, not independently rerun tests.

## Initial disposition

The medium and urban groups read as Japanese apartments through repeated domestic doors/windows, exterior access decks, separate balcony decks and guards, modest utility fixtures, flat waterproof roofs and compact paved sites. The L/U courts retain open sky. No blocking geometry issue was found in the inspected medium group. Further approach-route inspection found the ID 31 issue below. This is not certification of every interior room or a building-code assessment.

The initial court implementation is **not accepted** until its common routes are repaired. The following defects were reported promptly to the coordinator and court author:

1. **ID 64, disconnected rear access.** `Author::balcony` generates a one-metre-high end return at each gallery end. The inward returns at x approximately ±2.44, z −6.60…−5.15 block the short core bridges. Independently, the two bridge slabs occupy x −2.455…−0.905 and +0.905…+2.455, leaving an unsupported central gap behind the lift. The core rear doorway is on the left; the right wing cannot reach it across that gap. The initial rear image visibly shows the two disconnected stubs. Required correction: continuous supported rear cross-gallery around the lift, with open joins into both wing galleries and suitable outer guards.
2. **ID 65, bridge through an uninterrupted gallery guard.** The bridge centered at x ±3.47, z −3.72 crosses the continuous courtyard gallery parapet at x approximately ±3.925. Required correction: guard openings matching the supported bridge width. The route around the core's front corner also needs adequate width: the original core wall ends at z −3.10 and the original bridge front guard begins at z −2.58, leaving only about 0.52 m.
3. **ID 80, lobby through an uninterrupted gallery guard.** The cross-lobby deck spans x −2.4…2.4, z 0.295…1.545 but crosses the inner-gallery parapets at x approximately ±1.235. The gallery end returns at z approximately 0.355 close the alternate entry. Required correction: open the guard where the cross-lobby meets each gallery and retain guards at exposed edges.
4. **ID 65, dwelling-entry legibility.** The common access galleries initially serve only repeated living-room sliders; the only explicit doors are at the rear service returns, behind end returns. Establish explicit apartment entrance doors along the common access route, with domestic glazing separately identifiable. This is a functional typology correction, not a preference for a facade colour.
5. **ID 31, garden approach pinched by bench and planters.** In `urban_residences.cpp`, the bench occupies x −0.75…0.75, z 0.16…0.64 across the central walk. Flanking planters occupy x ±0.975…±2.325, z 0.775…4.525, while the wing inner walls are at approximately x ±2.65. The diagonal bench-to-planter gap is approximately 0.262 m and the outer planter-to-wing gap is approximately 0.325 m. A normal-width pedestrian cannot reach the offset core entrance from the garden without crossing furniture/planting. Move the bench off the arrival route or reshape the planting, then test the street-to-core approach with width. Existing urban headroom probes start behind the lobby door and do not cover this approach.

Coordinates refer to source inspected before the court author's follow-up repairs. Updated source, exported mesh and images require a closing verification.

## Integration and budget observations

All thirteen canonical metrics initially satisfy Near < 50,000 vertices and Far < 9,000 vertices. The closest budgets are ID 31 Near = 49,296 and ID 63 Far = 8,832. Any subsequent geometry additions must be remeasured.

The catalog preserves old built-in entries in `legacy_revisions_` before replacing the thirteen active slots with revision 2. The new complete-site identity checks require the expected UUID, provenance, use/density/level, authored footprint/frontage and unit scaling; the umbrella additionally excludes transformed documents. Direct construction reserves the authored entire footprint. No fatal integration defect was found in this code inspection. The canonical review log reports archive/editor/runtime/save/growth/rotated-construction/LOD checks passing; this independent reviewer did not rerun that suite.

## Closing source/isolated-image review

The five circulation/typology findings above are closed on the revised source:

- ID 64 has a continuous 5.0 × 2.1 m rear cross-gallery around the lift and open inward gallery ends. The refreshed rear Cycles view visibly confirms the formerly missing bridge span.
- ID 65 has openings at its bridge/gallery crossings, a wider front cross-landing with a one-metre-wide tested walking prism, and separate oak dwelling doors and living glazing along the courtyard. The redundant rear service-return door was changed to a high-sill service window, retaining the protective gallery end guard. The refreshed oblique view shows the explicit entrances and revised bridge.
- ID 80 has the gallery guard/end openings at the cross-lobby. Its refreshed oblique and roof views show coherent stepped terraces, apartment entrances and the open front slot.
- ID 31 has its bench moved into the left pocket, shorter planters and a supported 0.8 m approach to the offset core entrance. Source inspection of the extended triangle support/body-height tests confirms they cover the previously missed street-to-lobby approach. The author reports that restoring the old bench position makes the test fail.

The independent reviewer inspected the revised helpers and source, and the updated 31 roof, 64 rear, 65 oblique, 80 oblique/roof Cycles images. The authors ran the actual-mesh checks; the reviewer did not claim those as independently rerun checks.

One final image issue was reported and closed separately: the ID 31 roof view at 18:57:10 showed a black L-shaped patch where the new cross-path overlapped the central paving at the same y = 0.13 top surface. The author replaced this with nonoverlapping paving pieces joined at x = 0.9 and z = 0.2. Independent inspection of the refreshed roof image confirms that the black patch is gone; source inspection confirms the coincident top faces were removed. No geometric or isolated-image blocker remains from this review.

No request for extra cosmetic detailing is a release blocker. Full final native eight-view acceptance remains separate from this source/isolated-image record.

## Final native DX12 image review

Final-build contact sheets are in `docs/visual-reviews/residential-rebuilds-2026-10-09/house-ID-native.jpg`; originals are in `out/visual-reviews/residential-rebuilds/dx12`. Each sheet has front, three-quarter, rear, left, right, roof, street and night views. The coordinator records the executable/source identity for this capture run. This reviewer records only images actually inspected.

|IDs|Views inspected|Disposition|
|---|---|---|
|5, 6, 7|All eight contact-sheet views per ID; full-size 5 front/left and 6 rear|Pass. Openings remain visible, walls and slab edges are continuous, stairs have their supporting members, and roof/ground fixtures remain attached. Dark rear/left faces are shadowed surfaces, not missing faces. No new rendering correction requested.|
|30, 31, 40, 55, 61, 62|All eight contact-sheet views per ID; full-size 31 roof, 55 left and 62 street|Pass. ID 31's black paving patch is absent and its garden remains open. ID 55 retains the paired stair bays and visible side connections. ID 62 retains the gallery turn, stair supports and courtyard. ID 30's setbacks and side openings remain consistent between views. No missing rasterized facade/opening or floating major member was found.|
|63, 64, 65, 80|All eight contact-sheet views per ID; full-size 64 rear, 65 street and 80 street|Pass for geometry. ID 63 retains its courtyard/daylight slots; ID 64's rear gallery now spans the centre; ID 65 retains the bridge circulation and separate dwelling entrances; ID 80 retains its setback terraces, glazing/partition layers and central entrance slot. Very dark rear/left walls still have opaque silhouettes and aperture outlines, with no visible sky holes from face culling.|

All 104 views in the first frozen-geometry native run were inspected. The coordinator subsequently corrected ID 5's small-tile scale to 0.90 m and all thirteen roof material mappings to `roof_waterproof_japan_02` at a 4 m repeat, matching production material contracts. Geometry was unchanged.

**Final material-image acceptance: PASS.** The independent reviewer reopened and inspected every refreshed eight-view sheet for IDs 5, 6, 7, 30, 31, 40, 55, 61, 62, 63, 64, 65 and 80: 104 final view tiles in total. Roof surfaces remain distinct from walls, glazing, equipment and vegetation; the material correction introduced no missing surfaces, unwanted facade recolouring, oversized visible roof pattern, or renewed paving artifact. The earlier circulation corrections remain visible. No unresolved acceptance finding remains.

The final manifest is `out/visual-reviews/residential-rebuilds/dx12/manifest.json`, build `web-ui-release`, executable SHA-256 `351A7BF970D394EDA4756D17ABB8C62176F6D49804D5B516EDB4D5422A14BF36`. The final contact sheets were produced from its consolidated image set. Independently hashing all 104 listed PNG files found **zero mismatches** across thirteen IDs. The coordinator reports 17/17 related tests and the required build passing; the independent reviewer did not run the shared build/test suite.
