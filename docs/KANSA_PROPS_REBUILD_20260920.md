# Rejected prop reconstruction — 2026-09-20

Implementation coverage for all eighteen delegated rejected prop rows. Original
audit grades and PNG evidence are unchanged. The approved stand-alone bicycle,
parcel tree, benches, bins and other unlisted prop families retain their geometry.

| Audit row | Actual geometry reconstruction |
|---|---|
| placed/00_vending_machine | Shared full-height folded cabinet, adjustable feet, fifteen bottles/caps/labels, individual selection buttons, card/coin equipment, delivery flap, raised original side badges, rear service door/vent slats/screws and power lead |
| placed/01_tree | Existing approved detailed leaf-card tree retained above a new forty-segment hollow curb planter, recessed soil and scattered pebbles; trunk rooted into soil |
| placed/04_flower_bed | Four-walled coping planter with recessed soil, fifteen individual stems, cambered leaves, six-petal flowers/centres and irregular gravel |
| parcel_life/06_garbage_net | Five tied three-dimensional bags under 284 draped net segments, crossing fine mesh and weighted edges; no solid green cuboid |
| parcel_life/07_vending_machine | Same physical cabinet and front/side/rear reconstruction as placed vending |
| parcel_life/08_banner_flag | Weighted two-part base, vertical pole/crossbar, ties, rippled double-sided fabric and existing Japanese banner sign |
| parcel_life/09_sandwich_board | Four inclined A-frame legs, top hinge, separate board faces, timber frame, menu/price plates and side restraint rods |
| parcel_life/11_bike_parking | Two full-size bicycles at approved wheel diameter/axle/saddle scale, wheel stops and hoops, supported overhead shelter, sign and paving |
| parcel_life/18_planter | Hollow four-wall planter, coping/recessed soil, seven irregular shoots with individually cambered leaves and pebbles |
| parcel_life/20_parked_kei | Production road-vehicle style 0, unchanged real proportions, tyre contact and smooth body normals; full physical envelope reserved for placement |
| parcel_life/21_parked_sedan | Production road-vehicle style 1 with its own sedan shell and full-size body/tyres, not a scaled parcel proxy |
| parcel_life/22_parked_van | Production road-vehicle style 4 with full cargo body, doors, running equipment and cab |
| parcel_life/23_parked_truck | Production road-vehicle style 5 with full-height/length cargo body, chassis and separate cab |
| parcel_life/24_pedestrian | Production articulated pedestrian generator at adult scale, smooth body volumes, clothing, shoes, face/hair; static standing pose |
| parcel_life/25_cyclist | Full-size reviewed bicycle proportions plus a posed rider with pelvis, torso rings, bent thigh/knee/shin, feet on pedals, arms/hands on handlebar and face/hair |
| parcel_life/31_shrub | Two overlapping irregular approved masked-leaf clusters at shrub scale, preserving the shared actual foliage construction |
| parcel_life/32_air_conditioner | Folded condenser case, support feet, five fan blades behind concentric/radial wire guard, rear coil slats, service label and paired refrigerant connections |
| parcel_life/33_side_cycle_court | Two full-size bicycles with wheel hoops on a reserved side-lot paving compound, rear rail/columns and clear front manoeuvring apron |

## Contracts and checks

The four parked variants call `build_parked_road_vehicle_visual`; they do not
maintain a duplicate car generator. Heading conversion preserves local parcel
frontage. Actor structural codes 30/50 and packed normals are retained in the
CPU mesh, along with code 52 for production vehicle lamps. Renderer near-batch uploads must preserve those actor codes, rather
than overwrite them with the default parcel code 254.

Per-parcel near-only limits are explicit at 32,000 vertices / 150,000 indices /
28 logical instances. Each model reserves its full geometry and physical
envelope; failed additions roll back atomically. Existing selection seeds,
simulation IDs and building-clearance checks remain intact.

`parcel_life_dressing_tests.cpp` checks all 34 families: finite geometry, index
and material/normal contracts, determinism, rotated local coordinates, credible
adult/rider dimensions, parcel bounds, exact building exclusion and bounded
production budgets. The rebuilt families also have stronger geometry minimums.
Manual props retain ground-contact/preview checks. MSVC `/Zs /W4 /WX` passes on
the implementation and tests. A separately linked regression executable using
the successful web-ui-release library and updated parcel source passes all 34
families and 2,560 naturally selected lots: maximum 24,643 vertices / 111,678
indices / 20 props, with zero rejected selections. Freight specimens use a
40%-covered delivery-yard fixture because the ordinary 55%-covered specimen's
2.075 m side gap correctly excludes full-size vans/trucks; live placement rules
are unchanged. Final shared rebuild and visual review remain coordinated by the
parent. This note does not reassign audit grades.
