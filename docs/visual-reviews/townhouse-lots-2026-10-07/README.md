# Two Tone Townhouse — compact kei-car lot

Current implementation and evidence: [household detail review](HOUSEHOLDS.md).
The revision-5 lot study below is retained as historical design context; its
Library identity still serves the prior lot overview pending the household upload.

## Historical lot study — revision 5

Built-in 44 only. Baseline: `d0ea9874b83ea2980fec28a6d9ee58ae74414967`.
House geometry, six palettes, protected materials, catalogue identity and saved
parcel/binding data are unchanged. This is a fixed layout study, not a parcel
resizing operation or a general parking system.

## Layout and measured clearances

- Replace exposed metal perimeter fencing with solid low masonry: 0.79 m body
  plus 35 mm coping where there is room; retain 0.275 m drainage boundaries in
  tight service spaces. The frontage remains open for entrance and cycles.
  Full-height walls now have modest 400 × 200 mm rectangular mortar joints
  using existing rough material flags and thin surface relief. Continuous caps
  remain; decorative pierced blocks and weathering are explicitly deferred.
- Compact comparison fixture: 8.2 × 8.2 m, house binding offset (-1.15, +0.4 m),
  versus the previous 11.2 × 9.4 m with offset (0, +1 m). Parcel centers in the
  exporter keep the house and road at the identical world positions. No saved
  real parcel is resized or moved. Narrow fixture: 4.6 × 8.2 m, no car or shed.
- Left and rear gardens are removed from the fixed study. Roughly 0.65 m left
  equipment clearance and 0.64 m rear condenser clearance remain inside the
  walls. Roof overhang, drainage and utility access are not forced to zero.
- Parking is now explicitly **kei-only**, 2.5 × 4.2 m. Production style 0's
  conservative mirror/bumper envelope is 1.667 × 3.48717 m. The previous
  2.7 × 5.4 m bay was reasonable for the 2.11 × 4.731 m production sedan,
  but visually long for this kei car. It must not be used for sedan/van parking.
- A 1.50 × 0.85 m shed now follows the actual rear boundary, retaining a
  0.35 m gap behind it inside the wall. Its front becomes a continuous
  2.45 × 2.605 m handling apron in the compact fixture (0.95 m minimum).
  A left-aligned kei leaves at least 0.70 m on its right for access from the
  street. Shed and apron avoid the conservative utility envelope. Two 380 ×
  150 × 60 mm wheel stops sit immediately behind the kei rear tyres, using its
  production rear axle (-1.26 m) and half-track (0.6525 m). Stops clear the tyre
  volume at their 60 mm height, the undertray, side route and shed apron. No shrub bed.
- Actual clipped property, original parcel bounds, conservative flatness and
  building presence remain prerequisites. The production 35 mm road separation
  fix is preserved. No generic citywide dressing or ownership inference changes.

The vehicle is **review-only actual production geometry**, not newly spawned
runtime parking. `townhouse_vehicle_access` remains false in normal placement.
The review enables it only with a production-accepted curb opening. Storage
fitting is independent of that vehicle-access permission: normal placement
retains the shed whenever its apron, pedestrian route and clipped bounds fit,
without adding parking pavement, stops or an unverified driveway. Runtime furniture
is regenerated deterministically; there is no new save state.

## Evidence and delivery

[Single CPU photo in Library](https://chatgpt.com/api/library/files/libfile_d75fc51fd0288191af9a4654cdb3a13f/download)

- Same Library identity: `libfile_d75fc51fd0288191af9a4654cdb3a13f`.
- Confirmed version **4**, replacing version 3 with an optimistic version guard.
- File ID: `file_00000000273c81f6b52811f64c803a76`.
- PNG: 1400 × 1200, 1,730,254 bytes.
- SHA-256: `c91b01f04eded91cf2b5dda3ef929557fa07e1175d70c377b4315d1caae2ab1a`.
- Local inspected result: `/workspace/townhouse-final-photo/townhouse-lot-comparison.png`.
- `preview-evidence.json` records mesh/image/source hashes. No PNG added to Git.

Actual production house, parcel dressing, road and kei triangles in one clean
three-quarter view. Blender 4.3.2 Cycles CPU, 64 samples,
seed 44; actual albedo textures, no missing textures. Road furniture density is
zero in the review export to expose the roof; runtime tuning is unchanged.
Road/car shader effects are approximated. This is not a native DX12 screenshot.
The complete single photo was opened and inspected before Library replacement.

Reference JPEG `libfile_fa1fe17d44148191a3572dcc1b65463f` could not be downloaded:
fresh Library materialization and one bounded retry both returned download
failure. No readable JPEG was obtained, so this work follows the user's written
instructions and does not claim direct executor inspection of the attachment.
The follow-up parent review did inspect the photo and described rough gray
rectangular blocks, clear joints, a thin cap and sparse decorative holes; the
modest joint correction follows that supplied description.

## Validation and geometry cost

Release: all seven targeted CTest tests passed (10.43 seconds):
`metroplex_growable_physical_bounds_tests`, `metroplex_product_geometry_tests`,
`metroplex_parcel_life_dressing_tests`, `metroplex_road_driveway_access_tests`,
`metroplex_asset_preview_tests`, `metroplex_townhouse_theme_review`,
`metroplex_townhouse_lot_review`.

The lot test covers 150 production ground-plan size/scale/rotation/neighbor
scenarios, 128 seeds × 2 fixtures × 4 rotations, clipped/original containment,
road seam, actual rotated wheel-stop vertices and tyre clearance, normal storage
without a parking permission, real rotated vehicle vertices plus 70 cm clear route, shed/bay/wall
separation, rejected slopes/encroachment, saved offsets and surface-only LOD.
Theme review retains all six palettes over 2,048 seeds and serialization/LOD
checks. Python scripts compile; `git diff --check` is clean.

| Seed 44 | Before vertices / triangles | After vertices / triangles |
|---|---:|---:|
| Narrow lot only | 318 / 492 | 240 / 360 |
| Roomy lot only | 1,438 / 2,172 | 1,136 / 1,704 |
| Narrow house + lot | 5,078 / 2,858 | 5,000 / 2,726 |
| Roomy house + lot | 6,198 / 4,538 | 5,896 / 4,070 |

After lot part counts are 30 narrow / 142 roomy. Road and review car excluded
from this table. The unchanged review kei adds 13,670 vertices / 18,408 triangles
on both sides and incurs no new runtime cost. Max lot budget remains 1,800
vertices, surface-only LOD 400 vertices.

## Reproduce

With CMake, Ninja, C++20, Blender, Pillow and Git LFS on PATH, from the committed
repository, use `python3 scripts/reproduce_townhouse_lot_review.py --output /tmp/townhouse-review`.
It archives HEAD into an isolated temporary tree, substitutes only the baseline
lot header for the before export, restores the current header, and builds/renders
both fixtures. The revised wrapper was syntax checked; the equivalent two
header builds, exports and rendering were run directly in this session.

Exporter: `tools/townhouse_lot_review.cpp`; renderer:
`scripts/render_townhouse_lots.py`; comparison/hashes:
`scripts/review_townhouse_lots.py`. Before exports use the `baseline` argument.

Windows Debug/Release, native DX12 and `web-ui-release` acceptance remain
unverified on this Linux executor. No evaluate/check BAT or Gemini API was run.


Single-photo reproduction after exporting the current meshes:
`python3 scripts/review_townhouse_photo.py --meshes /tmp/exports --textures /tmp/townhouse-review/comparison/textures --output /tmp/townhouse-photo`.
The script uses the existing production albedo textures, renders the actual mesh
with `render_townhouse_lots.py --single`, and adds only a small truthful CPU label.
The render and packaging steps were run and visually inspected in this session.
Additional assertions confirm actual rear-boundary alignment, the 2.605 m usable
compact apron and separation from boundary walls. No saved parcel moved.
