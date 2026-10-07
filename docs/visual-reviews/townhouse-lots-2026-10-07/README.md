# Two Tone Townhouse — bounded frontage experiment

Built-in 44 only, based on `6519e5e34ba4333fd3c70949cc46b71e44b70bb4`.
The house shell, catalogue ID, 4.6 × 7.4 m authored envelope, all material
slots, six palettes and two paint batches remain intact. The front garden
wall/coping and their three pots are replaced by an open entrance approach
and a 2.0 × 0.67 m bicycle pad with a low locking rail. The side boundary,
mailbox/intercom, water heater, condenser, foundation and drainage remain.
The generic oversized plinth is replaced with support beneath the actual
3.98 × 6.28 m house foundation. Other houses keep their existing dressing.

## Scope and explicit limitation

**Normal placement integrates the narrow frontage. Automatic car parking is
NOT enabled.** A separate fixed roomy study uses the same production lot
builder with `townhouse_vehicle_access=true`, after its road curb opening is
verified by the production road query. No ordinary caller sets that flag.
The existing asynchronous lot context has no accepted driveway-ramp data;
lot dimensions alone cannot prove that a car can cross the sidewalk/curb.
Connecting accepted road-access metadata to normal lot placement remains work
for a later change. This experiment does not create parking simulation,
vehicles, new save fields, a road network edit or a citywide curb redesign.

The fixed study is 11.2 × 9.4 m, scale 1, with saved local offset (0, 1).
It has exactly one 2.7 × 5.4 m bay, supporting a 1.85 × 4.7 m car envelope,
The production kei mesh is also measured at 1.667 × 3.48717 m, including
mirrors/bumpers, and tested with 0.60 m additional total width and 0.70 m
additional total length. The bay is 0.30 m beyond the authored house envelope and at least 0.15 m from the side
and rear property edges. The full-width mouth faces the street, with rear
wheel stops and a central drainage/expansion strip. The preview supplies the
matching 2.7 m road opening to the existing production road mesh generator;
the accepted opening lowers the actual curb/sidewalk, and existing roadside
prop avoidance moves the utility pole clear. No car model is squeezed in.

The planner uses the original parcel AND the road/neighbor-clipped property
polygon, in coordinates relative to the fitted building. It does not treat
the shifted building center as the lot center or infer new usable backland.
It rejects unsupported scale, missing body, clipped space and terrain range
above 8 cm. The approach is 1.16 m wide at scale 1, aligned to the actual
left-hand entrance; bike space is separated by 0.412 m in X. Side parking is
outside the complete authored utility/boundary envelope. New surfaces are
8 cm above sampled ground; the lowered road edge is 9 cm above flat ground.
The original source's +Z road frontage is established by zoned_parcel_bridge
and its persisted placement offsets, not by a random facing choice.

## Evidence

`townhouse-lot-comparison.png`: 2000 × 1720, 2,689,466 bytes.

- SHA-256: `886c04a1132c3bfeaa6711c42ff9c299e27ab91fa8de304238bcd5c3cce4c70f`
- Confirmed Library ID: `libfile_d75fc51fd0288191af9a4654cdb3a13f`
- File ID: `file_000000005e7c81f59239cb0ce667b1cb`, version 0.
- Library filename: `/townhouse-lot-comparison.png`.

The image was inspected locally and saved successfully through Library.
No LFS upload, Git image exception, theme-image overwrite or credential
change was made. Intermediate images and exported meshes are local only;
`preview-evidence.json` records their hashes.

Blender 4.3.2 Cycles CPU, 32 samples, seed 44, identical camera, daytime sun,
linear authored paint and sRGB albedo handling in all four views. All source
textures recovered. **CPU preview, not native DX12.** Actual production
house, parcel-life and road triangles are exported. Road procedural shading
is approximated; DX12 glass, emission schedules, relief and post-processing
are not reproduced. Before views use the original refinement header with
all new lot behavior inactive; all other fixture inputs are identical.

| House + lot, excluding shared road context | Vertices | Triangles |
| --- | ---: | ---: |
| Before, both lots | 7,442 | 5,700 |
| Narrow, 4.6 × 9.4 m | 4,816 | 2,402 |
| Fixed roomy study, 11.2 × 9.4 m | 4,848 | 2,450 |

New parcel extension geometry costs 8 vertices / 12 triangles for the
approach; roomy opt-in costs 40 / 60 including approach and wheel stops.
Surface-only LOD retains 24 / 36 for the roomy study and omits wheel stops.
The total decrease also reflects removal of competing generic lot dressing.
These are geometry counts, not a GPU frame-time benchmark.

## Validation and reproduction

Linux GCC Release build, CTest **7/7 passed**: townhouse lot review, townhouse
theme review, product geometry, asset preview, growable physical bounds,
parcel life dressing and road driveway access. The lot test exercises 128
seeds × 2 lot sizes × 4 rotations, original/clipped boundaries, car envelope,
unverified-curb/steep-ground rejection, saved placement and surface-only LOD.
Theme tests cover 2,048 seeds, all twelve appearance IDs, protected material
slots/vertices, serialization and full/compact/detail modes.

The final re-export was byte-identical to both after meshes used for the
Library image. Python scripts passed `python3 -m py_compile`.

The exporter additionally checks that the actual production road query
accepts the fixed study's driveway before exporting its road mesh. Inspection
of the resulting image confirms the frontage and relocated pole.

```sh
cmake --preset release
cmake --build build/release --target metroplex_townhouse_lot_review metroplex_townhouse_theme_review metroplex_product_geometry_tests metroplex_asset_preview_tests metroplex_growable_physical_bounds_tests metroplex_parcel_life_dressing_tests metroplex_road_driveway_access_tests -j 4
ctest --test-dir build/release -R 'metroplex_(townhouse_lot_review|townhouse_theme_review|product_geometry_tests|asset_preview_tests|growable_physical_bounds_tests|parcel_life_dressing_tests|road_driveway_access_tests)$' --output-on-failure
python3 scripts/reproduce_townhouse_lot_review.py --output /tmp/townhouse-lot-reproduction
```

The reproduction script archives the committed checkout into a temporary
directory, swaps only the old house refinement header for the baseline,
then restores the current header and exports the new fixture. It leaves the
working checkout untouched. Dependencies: CMake/Ninja, C++20, Blender,
Python 3/Pillow and authenticated normal Git LFS texture reads.

Full application build was attempted but stops at missing `Windows.h` in
this Linux environment. Windows `web-ui-release`, native DX12/GPU acceptance,
Debug and full benchmark runs remain **unverified**. No `evaluate*.bat`,
`check.bat` or local Gemini API was run.
