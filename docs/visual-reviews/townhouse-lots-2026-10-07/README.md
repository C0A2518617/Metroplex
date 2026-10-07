# Two Tone Townhouse — compact multifunctional lot, revision 2

This supersedes the original frontage-only comparison. Built-in 44 only;
current baseline is `3c913443247fe169454751944cd5846827f92039`. The house shell,
windows, door, utilities, catalogue ID and all six palettes remain unchanged.

## Confirmed integration defect and fix

The earlier review used raw parcel corners. Production `parcel_ground::Plan::property`
clips property 35 mm inside the road corridor, while the original planner
required its whole path to reach the un-clipped parcel edge. Substituting the
real production property reproduced `continuous road approach` failure;
both lot sizes exported no extension at all (4,808 vertices / 2,390 triangles).

The corrected planner intersects the street end of each full-width strip with
the convex property's half-planes. It retains the intentional 35 mm separation
and keeps all original/neighbor/road bound checks. It does not enlarge a
property or waive containment. Tests reject a genuine 20 cm road encroachment.
A path reaches the legal street-facing edge, leaving only the existing drainage/
render-separation seam rather than losing the entire approach.

## Layout

- The entire frontage stays open for the 1.16 m entrance route and bicycle
  handling. The existing 2.0 × 0.67 m bicycle pad and low locking rail remain.
- Actual side/rear property edges receive 24 cm low block foundations with
  3.5 cm copings. Where clearance permits, light metal fences reach 82.5 cm.
  The fixed house-envelope side wall is removed so roomy parcels do not gain
  a second interior dividing wall. Narrow left-side utility space is left open;
  a rear boundary is omitted when rear service clearance is insufficient.
- A 1.50 × 0.85 m residential shed, 1.575 m high, is conditional on a separate
  0.95 m sliding-door work apron and a 0.90 m aisle to the open frontage. Its
  left-rear placement must avoid the enlarged house/utility envelope, clipped
  boundaries and parking. Compact lots omit it. Corrugated sliding panels,
  a handle and two stepping stones make its orientation legible.
- Spare side/rear strips receive actual curated gravel texture, not a raised
  whole-lot plinth. A small rear bed with two or three faceted shrubs is added
  only outside service and vehicle clearances. No tree blocks a window.
- Saved building seed gives restrained warm/cool shed enamel and shrub-count
  variation; it never shifts doors, fences, the walking route or parking.
  Missing space causes omission, not scaled-down furniture.

All furniture remains render-only and is regenerated from persisted parcel,
binding and building-seed data. No save schema, simulation entity or citywide
boundary/furniture algorithm changes. Conflicting generic dressing is still
suppressed only for this house revision.

## Vehicle-access limitation remains explicit

Normal placement still does NOT automatically create a car bay. The fixed
roomy study opts in after the production road query accepts its real sidewalk/
curb opening. The ordinary asynchronous context has no accepted driveway-ramp
metadata; no normal caller sets `townhouse_vehicle_access`.

The fixed 11.2 × 9.4 m study has one 2.7 × 5.4 m bay, two 50 × 15 × 8 cm rear
wheel stops, and a drainage/expansion strip. It is separated from the house
and shed apron. The production kei envelope, including mirrors/bumpers, is
1.667 × 3.48717 m and is tested with another 0.60 m total width and 0.70 m length.
Native road geometry lowers the matching curb and avoids the utility pole.
The house-only work does not silently claim complete dynamic driveway hookup.

## Geometry and LOD

| Actual house + lot, excluding road context | Vertices | Triangles |
| --- | ---: | ---: |
| Previous prototype with real clipped property, both sizes | 4,808 | 2,390 |
| New narrow 4.6 × 9.4 m | 5,078 | 2,858 |
| New fixed roomy 11.2 × 9.4 m | 6,198 | 4,538 |

New lot geometry alone: narrow **318 vertices / 492 triangles / 36 parts**;
roomy **1,438 / 2,172 / 176 parts**, at seed 44. The tested ceiling is 1,800
lot vertices; each boundary run is limited to five subdivisions. Counts include
all fence rails/pickets, shed details and shrubs, not only a parking rectangle.
This adds useful detail; it is not presented as an optimization saving.

Surface-only LOD retains paving, gravel, boundary foundations, shed silhouette
and door apron, omitting fence upper detail, shed corrugation/handle, shrubs and
wheel stops. Tests cap this layer at 400 lot vertices. Occupancy/layout remains
identical across LOD. These are geometry costs, not GPU timings.

## Validation

Linux GCC Release: **7/7 CTest passed**:

- `metroplex_growable_physical_bounds_tests`
- `metroplex_product_geometry_tests`
- `metroplex_parcel_life_dressing_tests`
- `metroplex_road_driveway_access_tests`
- `metroplex_asset_preview_tests`
- `metroplex_townhouse_theme_review`
- `metroplex_townhouse_lot_review`

The expanded lot review uses the actual production ground plan, adjacent
neighbor parcel and road corridor in **150 combinations** of four parcel widths,
three depths, five headings and three scales (excluding impossible fits).
It checks original and clipped vertex bounds, exact 35 mm street separation,
frontage openings, shed/parking separation, terrain rejection and real-road
encroachment. Another 128 seeds × two sizes × four headings checks repeated
saved-seed topology, positions and colors. The six-theme test continues to
check 2,048 seeds, protected slots/vertices, serialization and full/compact/detail.
Python rendering/reproduction scripts pass `python3 -m py_compile`.

Windows `web-ui-release`, native DX12/GPU acceptance, Debug and full benchmarks
remain unverified. The prior full application attempt stops at missing
`Windows.h` here. No `evaluate*.bat`, `check.bat` or local Gemini API was used.

## Image delivery

The inspected contact sheet contains paired narrow/roomy road-front views and
paired close views of the sliding-door apron, shed and service aisle.
Blender 4.3.2 Cycles CPU, 32 samples, seed 44: each before/after pair uses the
same daytime camera and lighting. **CPU preview, not native DX12.** All house,
lot and road geometry comes from production exporters. All required textures
are available. Road procedural shading is approximated; native glass,
emission schedules and post-processing are not reproduced.

- File: `/townhouse-lot-comparison.png`, 2000 × 2500, 4,260,089 bytes.
- SHA-256: `1c47cc429615ef3eb65e4fe15f2a28d3d801da22dfe2f97001d222a98b3b4051`
- Library ID: `libfile_d75fc51fd0288191af9a4654cdb3a13f`
- Current file ID: `file_0000000077d881f589b3a82afa38a486`
- Confirmed version **1**, replaced with expected-version **0**; prior image
  remains in history. Library save and local identity writeback succeeded.
- PNGs are not committed. The exact existing theme-image Git exception and
  original six-theme evidence remain untouched. No LFS upload was attempted.

`preview-evidence.json` contains hashes for all six rendered panels, the contact
sheet and their input meshes. Scripts reproduce the baseline in an isolated
archive by restoring the two old house/lot headers and matching adapter;
both baseline and new exports use production clipped property geometry.

```sh
cmake --preset release
cmake --build build/release --target metroplex_townhouse_lot_review metroplex_townhouse_theme_review metroplex_product_geometry_tests metroplex_asset_preview_tests metroplex_growable_physical_bounds_tests metroplex_parcel_life_dressing_tests metroplex_road_driveway_access_tests -j 4
ctest --test-dir build/release -R 'metroplex_(townhouse_lot_review|townhouse_theme_review|product_geometry_tests|asset_preview_tests|growable_physical_bounds_tests|parcel_life_dressing_tests|road_driveway_access_tests)$' --output-on-failure
python3 scripts/reproduce_townhouse_lot_review.py --output /tmp/townhouse-lot-reproduction
```

Dependencies: CMake/Ninja, C++20, Blender, Python 3/Pillow and normal authenticated
Git LFS texture reads. The reproduction wrapper leaves the working checkout
unchanged. The executed equivalent export/render steps produced this evidence;
the whole isolated rebuild wrapper has been syntax-checked, not rerun end-to-end.
