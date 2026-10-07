# Two Tone Townhouse: semantic theme prototype

Scope: built-in catalog index 44 only, based on the refined house at
`5820390b498612017d68a0ed3f25284e2ce39893`. No region, land-value, citywide
palette, shader, geometry, simulation or save-format changes.

`two_tone_house_refinement.h` adds six coordinated wall/roof paint palettes through the
existing `AssetAppearanceVariant` format: white/navy, beige/brown,
gray/charcoal, cream/muted green, warm white/dark gray and weathered/low chroma.
The attic infill (historically named Roof) follows the upper siding. The actual
standing-seam roof uses its own coordinated coating: navy, brown, charcoal, muted
green, dark gray or weathered gray-green. Its dedicated material also covers the
roof seams/fascia and entrance canopy. Shared metal trim (including gutters),
foundation, wood door, glass, curtains, nameplates, equipment and emissive lights
retain their authored materials.
The roof coating does not receive the micro paint-batch variation.
The upper sealant follows the upper paint at 80% brightness; lower seals retain
the existing separate dark metal material. Selection uses explicit material
roles rather than vertex height or a blanket multiplication of all materials.

Both wall regions use the existing pale refined siding albedo/relief at the
original scale. Reusing the dark charcoal albedo would multiply down the brown
and green paint into near-black. The original base document remains available
as the unthemed reference; its charcoal texture is unchanged. Native final
appearance still requires a Windows DX12 visual review.

Each theme has a canonical ID `townhouse-<theme>` and a `-micro` paint batch
with wall/sealant RGB multiplied by 0.99. These twelve precomputed appearances
fit the existing sixteen-appearance limit. The existing UUID/site-seed selector
chooses them deterministically and uses the same persisted seed across detail
modes. No new random source, per-frame color math, OKLCH conversion or save field
is introduced. Equal weights keep the six families equally represented. This
intentionally changes the visual appearance of existing built-in 44 instances
according to their existing seed; other homes retain their palettes.

`building_material_palette.h` already protects explicit appearances through
`growable_building_mesh.cpp`; that path is reused without modification. Existing
appearance-keyed full/compact/detail caches hold the materialized variants.
This is not a GPU-free claim: geometry still draws, textured shading still runs,
and additional variants can consume bounded template/cache memory. Native GPU
performance was not measured by the Linux CPU preview.

## Reproduce

Requires CMake, Ninja, C++20, Blender with Cycles CPU, Python and Pillow.
Run from repository root:

```sh
cmake --preset release
cmake --build build/release --target metroplex_townhouse_theme_review metroplex_product_geometry_tests metroplex_asset_preview_tests -j 4
ctest --test-dir build/release -R 'metroplex_(townhouse_theme_review|product_geometry_tests|asset_preview_tests)$' --output-on-failure
python3 scripts/review_townhouse_themes.py --output /tmp/townhouse-themes --fetch-textures
```

The review tool exports actual production Asset Preview triangles, vertex paint
colors, texture IDs, UVs and material flags. The Python driver retrieves only
needed textures with supported `git lfs smudge` (no credential or filter policy
changes). If LFS retrieval is unavailable, omitted textures are enumerated in
`preview-evidence.json`; do not describe that result as a full-texture preview.
The renderer produces six individual PNGs and `townhouse-six-themes.png`, with
identical camera, framing, light, sample count and seed. All are CPU Cycles
previews, not native DX12 captures. Albedo and paint are combined using production
UVs; DX12 glass reflection, emissive/window scheduling and its full shading model
are not emulated. Images are artifacts, not new repository LFS objects.

The focused regression validates the existing runtime document roundtrip,
2,048 persisted-seed samples, appearance reorder stability, reachability of all
twelve paint batches, six distinct high-contrast wall pairs and actual roof coatings, the <=1% micro
bound, allowed material roles, unchanged surface response, identical full /
compact / detail topology and positions, and explicit-appearance color
preservation through the production gallery transform. Elevated roof vertices
are checked against the dedicated coating in full and compact geometry;
protected vertex colors/flags are checked unchanged in all detail modes.

## Validation in this checkpoint

Linux GCC 14.2 Release: the three targets above build successfully. CTest passes
3/3: `metroplex_product_geometry_tests`, `metroplex_asset_preview_tests` and
`metroplex_townhouse_theme_review`. Python syntax compilation and
`git diff --check` also pass. Each canonical export has 5,640 vertices and
2,678 triangles. The five used albedo textures were retrieved through Git LFS;
none were missing. Blender 4.3.2 Cycles CPU provides the comparison images.
Native Windows DX12 smoke/capture, GPU timing and Debug builds were not run.

## Roof-scope correction

The first checkpoint (`0fcc6b8`) intentionally protected the visible metal roof,
so its six previews varied walls only. This did not satisfy the clarified
wall-and-roof theme scope. The correction targets `Standing seam coated steel`,
not the misleading legacy `Roof` slot (attic siding), and changes no geometry or
shared generic metal/equipment materials. The original comparison remains an
unchanged historical artifact; the corrected comparison is rendered separately.
