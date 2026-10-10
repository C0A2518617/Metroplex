# Industrial heavy rebuild — 2026-10-09

Authoring source: `engine/assets/industrial_heavy.cpp`; recognition/metadata:
`engine/assets/industrial_heavy.h`; production triangle verification:
`tools/industrial_heavy_clearance.h`. Shared catalog registration, appearance
variants, natural growth, save compatibility and `web-ui-release` integration
are owned by the parent industrial rebuild task.

These are original Japanese industrial site designs, not measured replicas.
All dimensions are metres. Lot centre is X/Z zero, pavement begins at Y=0,
its top is Y=.14, road frontage is +Z. Transform and growth scale are identity.
The complete paved lot, structures, equipment and planted buffers are authored
together. No generic lot dressing is required.

| Slot | Name | Lot W × D | Density/level | Distinguishing large forms |
|---|---|---|---|---|
|20|Metro Foundry|28 × 28|High/3|17 × 20m single manufacturing hall, long glazed roof monitor, independent sand/material shed, supported bag filter and silo|
|21|Automated Plant|30 × 28|High/3|26 × 17m broad low white hall, high small windows, orange loading equipment, modest detached entrance office|
|88|Urban Printing Works|18 × 22|Medium/2|15 × 14m three-level press/bindery building, tall loading floor, goods-lift overrun and paper-loading canopy|
|89|Coatings Chemical Works|30 × 28|High/3|14 × 18m three-storey process building, one-storey separate materials warehouse, two-storey office and closed-vessel containment yard|
|90|Metal Recovery Works|28 × 28|High/3|Two parallel pitched-roof sorting sheds, full-length flush weighbridge, open sorted-metal bins, separate two-storey office|

High industrial density describes process intensity; it does not produce a
residential tower. Main eaves heights are 7.5, 7.2, 10.5, 12.4 and 6.5m
respectively. Printing production slabs are at 4.3 and 7.4m; chemical process
decks are at 4.9 and 8.8m. Enclosed office upper floors are represented, but
office internal circulation and complete machinery interiors are outside the
exterior asset brief.

## Source observations and design assumptions

| Reference checked 2026-10-09 | Observed or supplied evidence | Original design assumptions |
|---|---|---|
|[Santoku open factory](https://www.e-santoku.co.jp/openfactory/)|Parent task supplied the official process-map description: material yard, electric furnace and sand processing are separate operations. Child HTTP retrieval failed; no exterior photograph was inspected by this author.|Monitor-roof hall, filter/silo layout, separate materials shed, all dimensions and visible rear elevations. No coal-fired chimney or smoke plume is implied.|
|[Yaskawa Nakama official tour](https://www.yaskawa.co.jp/company/tour/nakama)|Official text confirms integrated processing, assembly and shipment of industrial robots. Parent's image observation: broad low white hall, small high windows and orange doors. Child image fetch timed out.|Scaled urban hall, office position, loading geometry, supported HVAC and component canopy. No company logo reproduced.|
|[Nippon Paint Automotive Okayama announcement PDF](https://www.nipponpaint-automotive.com/wp-content/uploads/2023/02/389ec5cc82bbc9d98aadee4442d05480.pdf)|Primary PDF available; parent supplied the verified three-storey steel factory, one-storey hazardous-material warehouse and two-storey office description. PDF screenshot failed, so this author makes no photograph-match claim.|Urban-sized independent buildings, light cladding, closed tanks and containment, connected transfer pipes and roof scrubber. This is a fictional coatings process, not a process-engineering model.|
|Metal recovery reference|Parent supplied description of Toyokin steel sheds and separate two-storey office. The cited contractor page had a certificate failure and was not bypassed. No photo verified.|Two sorting sheds instead of the referenced four, metal bins, enclosed dust filter and weighbridge arranged to fit the lot.|
|Urban printing|No external image reference.|Original vertical urban printing works. Loading/press floor height, goods lift roof box, upper production windows and paper handling are design assumptions.|

## Openings, support and routes

Every window and doorway is cut from horizontal wall bands and piers. Glass
occupies only the aperture. Paired jambs plus individual head and sill members
surround the opening; no frame is a solid box over its glass. Truck bays are
open through the front wall and at least 6.5m into the interior. Shutter hoods
and folded panels remain outside that volume. Roof beams sit at eaves level,
on longitudinal girders and columns beside the walls. Roof equipment has
concrete sleepers or a support curb; ducts touch their receiving equipment.

The loading movement is a straight reverse from the adjoining road. This
does **not** claim an on-site U-turn for a full truck. The reserved vehicle is
2.5m wide × 6m long × 3.6m tall. The continuous swept test volume extends
from near the road boundary to 6.5m inside each bay. Pedestrian routes have
.8m clear width and 2m clear height and pass through real open doors. The
chemical warehouse additionally receives its own loading route.

| Slot | Truck centre X / front Z / swept inner Z | Employee X / door Z / inner endpoint |
|---|---|---|
|20|−3 / 7.5 / 1.0|−8.8 / 7.5 / 6.5|
|21|3.6 / 4.5 / −2.0|−9.3 / office front 10.8, rear 5.4, hall 4.5 / 3.5|
|88|3 / 4 / −2.5|−5.4 / 4 / 3|
|89|−5 / 6 / −.5; warehouse 9.5 / 7.5 / 1|−10.3 / office front 12.5, rear 7.5, process hall 6 / 5|
|90|−6.4 / 2.5 / −4|Office X=10 from Z=13.88 to 4, turn to X=7.7, enter sorting hall at Z=2.5 and end at 1.5|

`verify` clips every production triangle against the full reserved body
volume, including vertical and slanted faces, then checks pavement/slab
support at three lateral points every .3m. It is intended to run on both
Near and Far meshes. This is a game geometry check, not engineering or
statutory certification. Equipment maintenance gaps are authored but not a
complete maintenance-access simulation.

An independent review found that the robot office-to-hall covered link had
an unopened office rear wall. The office now has a genuine rear doorway,
and the continuous employee volume runs from the road through both office
doors and the covered link into the manufacturing hall. Near and Far checks
must use this extended route; a probe ending inside the office is insufficient.
The same review was extended to the chemical and metal recovery sites. Both
now connect the office rear door to a separate manufacturing/sorting door.
The recovery route has a right-angle turn; intersecting full-width swept
volumes cover that corner, not only centreline rays. These staff routes stay
clear of the lorry route, weighbridge and metal bins.

## Materials, LOD and identity

Material roles: 0 exterior cladding, 1 folded roof metal, 2 concrete, 3
structural steel/sash, 4 glass, 5 enamel doors, 6 process equipment, 7 paving,
8 safety markings, 9 earth, 10 planting. Slots 3/4/6/8/9/10 should remain
protected from wall palette changes. Existing library textures are reused;
there are no new external textures. Initial CPU review exposed excessive
repeating grime from the generic stained-concrete texture. The final wall
roles use galvanized corrugated sheet for foundry/recovery, fine maintained
white siding for robot/coatings plants, and precast concrete for printing.
Gutter/downpipe connection, glazing,
door recesses, supported equipment and large roof forms remain in Far;
fan housings, fine mullions, guard bumpers, downpipes, small loading contents
and route paint can be removed. Cylinder tessellation reduces from 16 to 8.

Recognition requires matching UUID, provenance prefix, industrial use,
per-slot density/level, exact lot metadata, scale range 1 and identity
transform. Edited or imported documents that do not match remain generic.
`distant_document` preserves identity, revision, resolved materials, name and
growable metadata, and clears appearance alternatives after resolution.

The foundry's baghouse outlet is at X=10.1, Z=−3.8, cowl top Y=9.21.
Only clean light process exhaust is visually appropriate there. Robot,
printing, coatings and recovery sites do not require black smoke.

## Verification ownership and limitations

The final frozen source, including staff connectivity and wall-material
corrections, passed the required `web-ui-release` build. The parent exported
the final production meshes and metrics to `out/visual-reviews/industrial-rebuilds`.
All 14 industrial models passed editor/runtime/save, growth, rotated
construction and LOD checks, including actual-triangle clipping of the full
truck and continuous pedestrian swept volumes in both Near and Far.
The table below is transcribed from that final export's per-slot metrics.

| Slot | Authoring objects | Near vertices / triangles | Far vertices / triangles |
|---|---:|---:|---:|
|20|194|6,776 / 3,308|4,848 / 2,400|
|21|205|7,368 / 3,588|4,992 / 2,496|
|88|156|5,512 / 2,692|3,672 / 1,836|
|89|363|13,584 / 6,552|8,936 / 4,412|
|90|392|12,504 / 6,252|9,192 / 4,596|

These are below 512 objects, Near 65k and Far 12k triangles per asset.
Parent task owns final visual evidence and native DX12 review; at this point
those images are pending. Parent acceptance report contains final visual
results and any remaining limitations. The technical pass does not imply a
completed visual acceptance gate.
