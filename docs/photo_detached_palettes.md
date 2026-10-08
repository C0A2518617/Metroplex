# Individual palettes for the four photo houses

The four houses keep their approved geometry and full lots. Their current
published revision is **3**; exact revision-1 legacy buildings and revision-2
charcoal photo houses remain resolvable for existing saves. The selectable
catalog still contains 82 assets. House44, house81 and all other assets are
unchanged. No price, footprint, capacity, save field or citywide district/era
feature is introduced.

|Slot|Palette repertoire and weights|
|---|---|
|37 / Broad Charcoal Deck|Photo charcoal 52; warm stone gray 26; clay taupe 16; warm white / oak 6|
|1 / Raised Entry Charcoal|Photo charcoal 64; navy slate / honey oak 24; warm gray / walnut 12|
|38 / White Loggia Charcoal|Photo charcoal 72; steel blue / white loggia 18; greige / white loggia 10|
|43 / Lantern Gable|Photo charcoal 58; umber gray / warm timber 27; midnight blue / walnut 15|

Each row sums to 100. These are conditional appearance weights for that asset,
not citywide quotas; catalog selection and the player's choices still determine
which houses occur. Small streets need not reproduce the percentages exactly.
Future colorful older houses are outside this change.

`photo_detached_palettes.h` authors coherent sets through the existing
`AssetAppearanceVariant` schema. The photo charcoal variant retains its stable
ID and exact original material appearance. Architectural roof/trim paint is
separated from equipment's previously shared black slots without changing
geometry. Alternate palettes override wall, roof, trim and timber finishes only.
Glass, emission, service equipment, concrete, vegetation and house38's white
recess remain authored. Existing warm-white siding is reused where charcoal
albedo cannot represent a lighter finish; UVs and physical texture scale stay
unchanged. There are no new textures or rendering passes.

Natural growth uses the existing deterministic weighted selector, keyed by UUID
and the saved building variation seed. IDs are sorted before selection, so
reordering the palette list does not change a site's choice. Current direct
construction derives a nonzero seed from the next building ID and UUID. Card
selection freezes it for both the actual-material ghost and commit, including
when natural growth occurs while the preview is open. Invalid ghosts keep the
existing red feedback. Other assets retain their prior direct-placement behavior.

The selected seed is stored in the existing building state. Failed payment does
not consume an identity; save/reload and undo/redo retain the same choice. There
is no direct-construction appearance selector in the existing UI. No new UI
selector or simulation preference is added here.

Immutable revision 3 separates the palette content from revision-2 cache keys.
Existing revision/appearance-ID mesh caches serve Near, Compact and Far.
Historical revisions are excluded from new-growth selection and the direct
palette cards. Future changes to an accepted palette or its weights should
publish another revision and retain the previous content.

## Reproduction

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_photo_palette_review metroplex_photo_detached_review metroplex_direct_construction_tests -j 4
ctest --test-dir build/web-ui-release --output-on-failure -R 'metroplex_(photo_palette_review|photo_detached_review|direct_construction_tests)$'
build/web-ui-release/bin/metroplex_photo_palette_review assets_source out/photo-palettes
python3 scripts/review_photo_palettes.py --output out/photo-palettes
```

The review exports real production Near/Compact/Far meshes after appearance
resolution, including shared props. Blender Cycles CPU renders each palette
under the same camera/light and a small street beside a matching charcoal-only
comparison. The street is a controlled visual fixture, not a new neighborhood
generator. Windows/MSVC/web-ui-release runtime and DX12/GPU acceptance remain
unrun in this Linux environment.

## CPU verification

Seven focused tests pass, including the new palette review, original detached
house review, direct construction, and four catalog/preview geometry contracts.
The palette review samples 20,000 deterministic seeds per house (80,000 total);
the largest observed deviation from its authored weight is 0.365 percentage
points. It verifies protected material slots and equipment faces, exact preview
topology/positions/UVs at all three LODs, exact charcoal colors/material flags
against revision 2, save/reload equality, rotations and cache isolation.

Production placement's existing fixed-height floating-point arithmetic varies
by at most 1.90734863 micrometres across different seeds in this fixture; the
test bounds that rounding by 2 micrometres. Same-seed reload and archived
charcoal comparisons remain exact. This does not represent a shape change.
The existing integrity checks retain all 78 untouched asset hashes and verify
the eight exact historical revision-1/2 documents, including after catalog
copy/move/reset. Geometry vertex budgets are unchanged.

All 161 Linux-compatible CPU executables built. The aggregate CTest run has
**165 passed, 13 failed and 1 unrun out of 179**, compared with **164 passed,
13 failed and 1 unrun out of 178** at baseline `060a1a9`. The failing/unrun
test names and statuses are identical; the new palette test is the sole added
result. Existing failures concern station/parcel geometry fixtures and the
runtime atlas path; the executable transfer validation needs the unavailable
Windows executable. This is not a passing aggregate or native runtime acceptance.

The [visual review and verification evidence](visual-reviews/photo-palettes-2026-10-08/README.md)
includes per-house sheets, a matched street comparison and the full result logs.
