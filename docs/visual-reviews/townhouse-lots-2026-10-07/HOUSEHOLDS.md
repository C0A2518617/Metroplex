# Built-in 44 household detail — 2026-10-07

Scope: this house and its existing parcel-dressing path only. Based on
`efd68673934a5289feb4cdba14fc06e580f106e3`. The compact footprint, entrance,
parking, wheel stops, 700 mm side route, rear-aligned shed and 35 mm road seam
remain unchanged. No saved parcels are resized. No generic citywide prop rollout.

## Implemented sets and existing fittings audit

Existing fittings included one side ventilation cap, functional letterbox /
intercom gatepost, condenser, heater, rainwater pipes, bicycle pad and locking
rail, and shed sliding-door handle. There was no outdoor socket, detailed
bicycle, household hose reel, parcel delivery locker or laundry rack on this
specific house. Existing fittings are retained rather than duplicated.

| Saved seed modulo 3 | Coherent household |
|---|---|
| 0 — cycling (example 42) | Detailed bicycle, parcel locker, umbrella stand with folded umbrella, empty wall drying pole |
| 1 — gardening (example 43) | Connected tap and hose reel, static towel/shirt, one planted pot, watering can, clipped broom and open dustpan |
| 2 — restrained (example 44) | Parcel locker and one pot |

A covered exterior socket and shed lock detail are shared where supported.
The one existing vent gains a flange, sloped hood, cheeks and louvres using its
existing material slots. The shed's existing handle is not duplicated.

The bicycle has open tyres/rims and spokes, a triangulated frame, mudguards,
handlebar/grips, saddle, crank/pedals, kickstand, rear rack and an open wire
basket. Braces connect the basket and lamp rather than leaving floating parts.
The 1.78 m long bicycle fits the existing 2.0 × 0.67 m pad. Its open street-facing
edge remains available for taking it out; this is not a claim of a private
full-width walking aisle in front of the narrow lot. The doorway and existing
locking rail are separate. The new parcel box is a lidded, hinged delivery
locker, distinct from the retained mail/intercom post.

The water point has a flange, tap/spindle, visibly connected inlet hose, axle,
open reel cheeks/spokes, coiled hose and crank. Laundry brackets attach in the
blank side-wall bay between existing windows, below the vent and inside the
car setback. Hanger and pegs support a shirt and folded towel. Thin closed cloth
and leaf meshes avoid coincident double-sided triangles and self-shadow errors.
Plant foliage, pot rim/soil, watering-can handle/spout/rose, broom bristles and
open dustpan identify the smaller household items at close range.

## Placement and honest runtime limits

`townhouse_household.h` contains a deterministic set planner and shared-vertex
geometry helpers. Per-item 3D volumes are sampled against the original parcel,
actual clipped property and conservative local flatness. Unsupported items are
omitted atomically by the planner; no object is squeezed or randomly displaced.
These physical-size fixed layouts require the unit-scale 4.6 × 7.4 m authored
house footprint. Scaled house variants omit these household additions instead
of silently shrinking a bicycle or changing the saved placement.

Side-wall and storage household sets require the safely fitted shed layout.
They also appear with normal vehicle access disabled: the existing planner
already fits storage independently from permission for a driveway. None of the
new objects enables a driveway or spawns a car. The car in the evidence remains
a review-only production kei mesh.

Laundry is a **static saved-seed variant**. This parcel path has no safe existing
time-of-day input, so there is no fabricated daily visibility or simulation.
Near quality uses detail_density >= 0.75. Lower existing detail-density settings
reduce ring segments, spokes and tiny fittings; this is the existing quality
control, not a new autonomous distance-based Mid tier. Far/surface-only residency
or zero detail density omits household props. House vent geometry follows the
existing authored-asset LOD path. No new texture, material slot, shader, draw
pass, save field or animation system was added.

## Tests and measured costs

Seven targeted Release tests passed: growable physical bounds, product geometry,
parcel-life dressing, road driveway access, asset preview, townhouse themes,
and townhouse lots. Final combined CTest run: 17.08 seconds. Six protected
palettes retain their existing 2,048-seed appearance/serialization/LOD checks.

The lot review retains 128 seeds × two fixtures × four rotations and the
150 production clipped-plan size/scale/rotation/neighbor matrix. New assertions
cover every requested household kind across three sets; actual vertices inside
per-item 3D volumes; non-overlapping items; doorway, bicycle extraction edge,
side windows, gatepost, heater/condenser, car bay and shed apron clearance;
nondegenerate triangles; real terrain elevation; deterministic geometry;
meaningful lower-detail reduction; and removal at far residency. Existing
wheel-stop, saved binding and road-seam assertions remain.

| Roomy household addition only | Near vertices / triangles | Lower detail vertices / triangles |
|---|---:|---:|
| Cycling | 2,172 / 3,836 | 1,316 / 2,244 |
| Gardening | 2,156 / 3,844 | 1,054 / 1,764 |
| Restrained | 300 / 468 | 210 / 320 |

Whole roomy lot including boundaries, shed and paving: cycling 3,308 vertices /
5,540 triangles; gardening 3,292 / 5,548; restrained 1,436 / 2,172. Far lot stays
312 / 468 (narrow 112 / 168). Whole lot ceiling is 4,000 vertices / 8,000 triangles;
far ceiling remains 400 vertices. Refining the existing authored vent adds
168 vertices / 84 triangles to the house. The review car's unchanged 13,670
vertices / 18,408 triangles are excluded from these costs and from runtime additions.

## Visual evidence and reproduction

The overview and eight-panel detail sheet use exported production meshes,
three actual saved seeds, original albedo textures and one daylight setup.
Blender 4.3.2 Cycles CPU, 32 samples, seed 44. CPU labels are explicit; road and
vehicle shader effects are approximated, and this is not native DX12 output.
A side camera sits in the real house/car gap to expose the tap, socket and hose;
other closeups reveal the entry, storage tools and lock without rearranging props.

Export each seed with the actual review executable:
`build/release/bin/metroplex_townhouse_lot_review assets_source /tmp/households/42 current 42`
(and repeat for 43 and 44). Then use
`python3 scripts/review_townhouse_households.py --exports /tmp/households --textures /tmp/production-textures --output /tmp/household-review`.
The textures folder can be produced by the existing lot-comparison script with
`--fetch-textures`. `--reuse-renders` only rebuilds the contact sheet and hashes.
The exporter, renderer and sheet workflow were executed and their output inspected.
`preview-evidence.json` records source, mesh, PNG hashes and the Library delivery status.

Windows Debug/Release, native DX12 and web-ui-release acceptance remain
unverified here. No evaluator/check BAT, local Gemini API, credentials change,
LFS policy exception expansion or Git image upload was used.


Delivery status: both PNGs are complete and visually inspected in
`/workspace/townhouse-household-ready/`. The current Library prepared-upload
helper failed at its hosted-app tools/list network preflight, both normally and
with a bounded network-enabled retry. Transfer/finalization did not start. The
existing overview identity `libfile_d75fc51fd0288191af9a4654cdb3a13f` therefore
remains version 4; no new Library version or detail-sheet ID is claimed. No
alternate direct upload or Git/LFS policy bypass was attempted.

- townhouse-lot-comparison.png: 1013726 bytes; SHA-256 `a1a6cdf25e985ba5e0899475d573fa4d1fa394e41701bb774ffb905a0d7fdb31`.

- townhouse-household-details.png: 9297241 bytes; SHA-256 `c8a62342f7e5ba4d9f3d3e5b9d90fa250e5ca5ced1467d7b4e25e89a57e7888a`.


## Approved Git image publication

After the Library preflight failure, the user authorized necessary review-image
exceptions, explicitly covering these two PNGs. Both are now checked in beside
this document with exact-file `.gitattributes` overrides. All game-asset LFS
patterns and the earlier six-theme image exception remain unchanged. No blocked
Library batch was retried. The parent will use the published bytes for its
supported Library writeback; this commit does not claim a new Library version.

- [Household overview](townhouse-lot-comparison.png): CPU preview, static
  saved-seed household, unit-scale layout; review-only car.
- [Household detail sheet](townhouse-household-details.png): three coherent
  sets and closeups; CPU preview, static laundry, unit-scale layouts.

The SHA-256 values above identify the exact published PNG bytes.


## Terrain anchor correction

Wall-mounted fittings and the bicycle/delivery/umbrella fixtures on the authored
pad now share the actual house foundation placement, supplied by both runtime
dressing paths using the fitted building footprint. Shed lock and tool clips use
the shed plateau; gardening props and the hose reel use their local support. The
tap stays on the house wall while its hose connects to the ground-supported reel.
House placement changes invalidate the dressing cache.

This remains a bounded fixed-layout prototype: rigid shed attachments and ground
props require level support within 1 mm; unsupported slopes omit those items. A
missing foundation anchor omits house-mounted props on terrain. The combined tap
and reel is omitted when the support differs from the house by more than 100 mm.
No parcel containment or clearance bound was relaxed.

The seven existing test targets pass (13.52 seconds), including new unequal-height
regressions across all four rotations, actual shed/lock/clip vertices, separately
grounded reel and wall tap, unsupported slopes, and cache invalidation. Existing
seed, saved placement, six-theme/material and LOD checks remain passing.

All six exported flat production meshes (seeds 42/43/44, narrow/roomy) are
byte-identical to the published image sources. Consequently the two CPU preview
PNGs remain valid and were not regenerated or transferred again. Geometry cost
is unchanged: roomy household sets 2172/2156/300 vertices and 3836/3844/468
triangles; roomy complete lot 3308/3292/1436 vertices and 5540/5548/2172 triangles.
The existing export/render scripts remain the reproduction path; run
`metroplex_townhouse_lot_review assets_source OUTPUT current SEED` for each seed.
`preview-evidence.json` records the unchanged mesh hashes and correction sources.
Windows/native DX12/web-ui-release acceptance remains unverified.
