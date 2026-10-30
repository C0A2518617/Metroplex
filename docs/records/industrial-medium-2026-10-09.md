# Industrial medium complete sites — 2026-10-09

Editable source: `engine/assets/industrial_medium.cpp`; public recognition and footprints: `engine/assets/industrial_medium.h`; swept-volume review: `tools/industrial_medium_clearance.h`.

These are original Japanese industrial site designs. They use metres, +Y up, +Z road frontage, centred complete-site origins, and asphalt surface y=0. Office walks sit 18 mm above asphalt; ground work slabs sit 20 mm above asphalt, avoiding coplanar visible faces. Roofs, yard paving, service equipment and stock are owned by each document. No trademark or real-company sign is reproduced.

| ID | Design | Complete site W × D | Growable density / level | Principal form |
|---|---|---|---|---|
| 18 | Assembly Works | 24 × 26 m | Medium / 2 | Two independently supported 7 m gabled production bays; small staff office at right |
| 19 | Freight Processing | 30 × 28 m | Medium / 2 | 19 m long low warehouse, three raised loading bays, supported 4 m projecting canopy |
| 85 | Prepared Food Factory | 24 × 24 m | Medium / 2 | White two-storey production block, continuous blue fascia, low window ratio, rooftop processing plant |
| 86 | Refrigerated Distribution Depot | 28 × 28 m | Medium / 2 | High insulated storage volume, two recessed dock seals, small staff office, external compressor compound |
| 87 | Timber Processing Yard | 26 × 28 m | Low / 1 | Open-sided 14 × 14 m pitched shelter, supported trusses, layered timber bundles and ground-supported logs |

## Reference observations and original decisions

The coordinating author inspected the following public reference pages and supplied their observations to this author. This author received those observations as text, and did not independently inspect the source photographs. External photographs are not copied into the repository.

| Source / observation supplied by coordinator | Design inference | Original design decision |
|---|---|---|
| [Tsukuba Gateway](https://www.yae.co.jp/projectstory/2495/): repeated warehouse bays, silver cladding, contrasting office, deep approximately 10 m projecting and 5 m high canopy | A supported loading eave is an important logistics silhouette | ID19 is a small rigid-truck depot, not a scaled-down copy of the campus; 4 m eave, 4.8 m canopy roof height, three bays |
| [Iina Juso](https://sekkei.hankyu.co.jp/works/case/architect/28.html): white two-storey food facility, blue accents, limited windows, outdoor AC and entry canopy | Food processing reads through hygienic massing, deliberate service equipment and staff separation | ID85 uses a 19 × 11.6 m block, ground loading opening and personnel entry, separate upper window, restrained blue fascia and roof plant |
| [Marushi timber facility](https://www.marushimokuzai.co.jp/tenryu/): candidate reference supplied, photographs not confirmed inspected | No image-specific claim is used | ID87 is an original compact timber-processing typology with open shelter, stock bearers, drying spacers and a clear forklift aisle |

Widths, heights, plans, unseen rear faces, opening placement, equipment and stock arrangements are original modelling assumptions. The assets depict building uses; no food processing, refrigeration or timber machinery simulation is added.

## Access, apertures, support and drainage

The sites accommodate short rigid delivery trucks. Their aprons support straight reversing from the road; there is no claim that an articulated trailer can turn within these compact lots. Vehicles are not miniaturized. No static truck prop occupies a loading bay. Staff have a separate concrete approach at the right edge of each yard.

The clearance helper clips every actual mesh triangle against continuous swept rectangular body volumes. It also probes supporting floors along the full route and across its width. It checks Near and Far through the shared review runner. Dock recesses are checked separately above the raised slab; trucks stop before levellers and seals. Thresholds/paint below 80 mm are outside body-collision volumes but support is checked. This is model geometry QA, not real-world transport or structural certification.

| ID | Vehicle or working sweep | Staff sweep | Loading geometry |
|---|---|---|---|
| 18 | Two 2.90 m wide × 3.60 m high approaches at x=-5.6 and 1.4, z=12.7 to -0.45 | 0.70 m wide × 2.05 m high at x=7.964 | Real 3.50 × 3.90 m openings; dark internal closure 2.2 m behind exterior wall |
| 19 | Three 2.70 m wide × 4.10 m high reverse approaches at x=-8,-2,4, z=13.7 to 0.7 | 0.70 m wide × 2.05 m high at x=10.892 | 3.40 m wide raised openings; separate 2.80 m wide, 2.90 m high, 1.25 m deep interior clearance |
| 85 | 2.60 m wide × 3.15 m high delivery approach at x=-5.1, z=11.7 to -0.55 | 0.70 m wide × 2.05 m high at x=6.8 | Real 3.20 × 3.50 m ground opening under a supported canopy |
| 86 | Two 2.60 m wide × 4.10 m high reverse approaches at x=-6.6,-0.3, z=13.7 to 1.7 | 0.70 m wide × 2.05 m high at x=9.988 | 3.20 m wide raised dock apertures; separate 2.70 m wide, 2.90 m high, 1.20 m deep interior clearance |
| 87 | 2.90 m wide × 3.60 m high front apron; 1.40 m wide × 3.20 m high forklift aisle x=-4.95 into open shelter | 0.70 m wide × 2.05 m high at x=9.088 | True open-sided shelter; stock and columns lie outside the aisle |

Walls are split around apertures. Jambs, head and sill are separate members; panes and door leaves are recessed. Loading bays have actual depth, reveal walls and overhead soffits. All large canopies have columns, beams and optional near-distance knee braces. Pitched roofs have ridge caps, gutters, connected downpipes and supported tie/diagonal trusses. Flat roofs have continuous four-sided parapet coping. Equipment has plinths, intake faces and connected pipes; roof plant has a service walking strip. The food roof equipment walkway is a service-space depiction; access to roof and full maintenance procedures are not modelled or certified.

Independent-review correction: every equipment riser now has a 220 mm horizontal elbow overlapping the cabinet and riser, plus a cabinet saddle; this closes the original 40 mm air gap. ID86's wall-connected supply now joins a 3.24 m overhead header at x=9.9, with two supported 240 mm branch drops penetrating the compressor tops at z=-7 and -10. The supply/header underside is y=2.68 m. The clearance helper additionally checks a continuous 700 mm wide, 2.05 m high service approach at x=7.8 and two 2.7 × 1.0 m compressor-front standing spaces, with floor support. These connections and supports remain in Far. The coordinating author reports that the final shared build and all-14 technical checks passed after this correction, including the new maintenance sweeps in both Near and Far.

## Materials, LOD and compatibility

Material slot 0 is exterior wall; slot 1 is roof; slot 2 is structural steel/frames; slot 3 is glass; slot 4 concrete; slot 5 asphalt; slot 6 blue architectural paint; slot 7 protected mechanical equipment; slot 8 dark seals/interiors; slot 9 timber; slot 10 safety paint. Existing textures include `wall_mortar_light_01`, `wall_corrugated_metal_galvanized_01`, `japan_house_refine_siding_warmwhite_v01`, `roof_metal_folded_factory_01`, `concrete001`, `asphalt001` and `japan_house_refine_door_oak_v01`. Paint variants should target architectural materials while preserving equipment, glazing, stock and safety paint.

Native image review found ID85/86's original mortar texture read as medium grey. Their slot-0 exterior texture was therefore changed to the existing `japan_house_refine_siding_warmwhite_v01` (manifest entry 122), preserving the pale base colour and all geometry. ID18/19/87 retain galvanized corrugated cladding. The coordinator reports refreshed final images are ready; independent review is finishing. This material-only correction did not change geometry counts.

Subsequent Cycles review identified an unsupported 0.82 m gap below the raised warehouse slabs in ID19 and ID86. Both now have a continuous concrete foundation platform from pavement y=0 to slab underside y=0.82, using exactly the existing warehouse footprint. Their front truck approaches and separate personnel spaces remain outside that footprint. The clearance helper additionally checks actual triangle coverage on rear and both side foundation faces at three elevations and three positions per face (27 points per raised warehouse), so a floating slab cannot pass through ground-support probes alone. The coordinator reports the final B3 required build and all-14 technical checks PASS after this correction; all 27 foundation probes pass in both Near and Far. Final exports below include the additional foundation box, and refreshed final images are ready for completion of independent review.

Far retains all roofs, supported canopies, large apertures, dock depth, staff entries, yard extent and principal stock silhouettes. It removes small grille louvers, some facade seams/yard paint, knee braces and detailed timber layers, and reduces log cylinder segments and gable infill bands. Separate frames remain visible around apertures at both distances.

Recognition requires the deterministic catalog UUID, `Metroplex industrial medium v2` provenance prefix, Industrial use, exact intended density/level, matching complete-site dimensions/frontage, scale interval exactly 1–1, and identity document transform. A historical revision lacking this provenance is not rewritten. Far preserves resolved material assignments and revision identity.

## Validation ownership and remaining evidence

The coordinating author owns catalog/CMake integration, production-mesher measurements, renderer captures and the required Windows `web-ui-release` build. This author did not run a concurrent build. The coordinator reports final B3 `web-ui-release` integration PASS and all 14 industrial assets' technical checks PASS, including the final pipe connections, supports, maintenance sweeps and raised-platform foundation probes in Near and Far. Final images are ready and independent rendered-image review is finishing; technical success does not establish visual or frame-time acceptance.

The final shared budgets are 512 authoring objects, 18,000 Near vertices and 10,000 Far vertices per document. All five assets are below these limits. Measured final production outputs, read from `out/visual-reviews/industrial-rebuilds/factory-{slot}-metrics.txt`:

| ID | Revision | Objects | Near vertices | Compact vertices | Detail vertices | Far vertices | Near triangles | Far triangles |
|---|---|---|---|---|---|---|---|---|
| 18 | 2 | 169 | 5,016 | 2,676 | 2,340 | 3,144 | 2,508 | 1,572 |
| 19 | 2 | 151 | 4,536 | 2,396 | 2,140 | 3,024 | 2,268 | 1,512 |
| 85 | 1 | 92 | 3,312 | 1,252 | 2,060 | 2,016 | 1,656 | 1,008 |
| 86 | 1 | 117 | 3,864 | 1,684 | 2,180 | 2,520 | 1,932 | 1,260 |
| 87 | 1 | 106 | 4,344 | 2,304 | 2,040 | 2,136 | 2,112 | 1,044 |

Every asset has 11 material slots. Exported complete-site dimensions match the footprint table above. The metrics paths identify local generated evidence, not an independently retained permanent artifact.

Visual acceptance must include front, side, rear, roof, low pedestrian and Far views. Particular checks are the two assembly ridges, deep freight canopy, food staff entry distinct from loading, cold rubber seals around visible recesses, and timber-shelter opening/aisle continuity. Global illumination, glass response, shadows, draw calls, GPU/CPU timings and large-city repetitions remain the shared native acceptance responsibility.
