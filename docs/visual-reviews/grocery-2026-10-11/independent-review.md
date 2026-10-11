# Independent final grocery review — 2026-10-11

Reviewer: towers_c, separate from grocery geometry/material authoring and final renderer. Status: Compact defect corrected and final recapture independently accepted. Scope: Corner Grocery ID 8 revision 2, actual production mesh CPU captures and immutable revision comparison. No engine changes or further LFS upload attempts were made during this review.

## Actual pixel inspection

Viewed `grocery-overview.jpg`, `grocery-8-comparison-contact.jpg` (19 current frames) and `grocery-8-before-contact.jpg` (3 revision-1 frames). Then inspected the archived 1000×1000 entry, rear, roof, Far, night-entry, Compact and all three palette JPEGs individually using the image viewer.

- Entry: central aisle remains open between supported produce tables; sign and price lettering face the camera correctly. Produce texture cells show the intended separate foods without visible adjacent-cell bleed. The right interior shelving reads behind the real opening rather than across the aisle. No newly visible floating table legs, entry blockage or torn wall joints.
- Rear: closed service leaf, frame, handle, wall light, supported condenser and connected downpipe read coherently; no visible wall sheet through the leaf or floating service equipment.
- Roof: ridge, roof planes and perimeter edges remain continuous; no observed duplicated-face stripes or missing roof patch. The image alone does not establish absence of every possible coplanar triangle.
- Far: roof, canopy, tables, food surfaces and sign remain identifiable. Near loose produce detail is reduced as expected.
- Night entry: interior shelving becomes warmly lit while produce stays opaque and does not become a glowing room texture. This is the CPU adapter result, not native shader validation.
- Palettes: sage, blue and muted rose canopy variations remain restrained. Produce photographs, signage and window glazing do not inherit wholesale palette recoloring.
- Initial Compact defect: the canopy lost its colored stripes in the first capture. This was reported to the parent and corrected with grocery-specific facet selection. In the final 32-sample Compact PNG, independently viewed at full resolution, both the sloping canopy stripes and front valance colors are restored. Final Near/Far and all three palette frames were rechecked on the regenerated 19-frame contact sheet; no new defect was observed.

The Compact canopy loss was confirmed by the parent as a real facet-selection defect, not an intentional detail reduction. The parent fixed the two grocery-specific face classifications; final full-resolution Compact and regenerated contact sheet inspection confirm the visible correction. The reviewed failing frame is preserved as `pre-fix-grocery-8-compact-cpu.jpg`, with `pre-fix-compact-provenance.json`. No other concrete visual defect requiring a source change was found in these views. The current archive contains 19 current plus 3 old captures; old front, three-quarter and rear are directly comparable in the overview.

## Final source identity and compatibility

After the correction, independently checked every recorded source SHA-256 across all 19 records in `out/visual-reviews/grocery/render-evidence.json`: no differences. All current frames record 32 samples. The final Compact PNG and final contact sheet were viewed directly from that output directory before archive copying.

Compared complete JSON records keyed by `(slot, revision)` from `out/grocery-baseline/baseline-catalog-hashes.json` against `out/grocery-final3/final-catalog-hashes.json`, independently of the baseline agent's summary:

- Baseline: 164 revisions; final: 165 revisions.
- Missing baseline revisions: 0; changed baseline records: 0. This comparison includes document hash, production Near mesh hash and vertex/index counts.
- Sole addition: slot 8 revision 2, document hash `15913495342470678745`, Near mesh hash `2972051361409000762`, 8,552 vertices / 11,400 indices.
- Slot 8 revision 1 remains document hash `3502104844199460651`, Near mesh hash `8769863753604006908`, 17,904 vertices / 22,068 indices.

Earlier read-only implementation review checked archive insertion, site dispatch, exact footprint, palette seed persistence, paid rollback, shared-prop membership restore, synchronous/asynchronous paths and texture encoding. The identified missing canonical Building/frontage guards were subsequently added by the parent; the validation owner reports the final 190-test run as 173 passed, 16 existing failures and 1 not run, with all 17 unsuccessful reasons matching the baseline. This reviewer independently checked the final3 revision records but did not rerun that aggregate suite.

## Limits and delivery

These are Linux Cycles CPU images from production meshes with an explicit material adapter. They do not prove Windows/DX12 execution, native texture filtering, GPU performance, or resolution of pre-existing vertex corruption. Independent review did not rerun the aggregate suite or change its thresholds.

LFS verification/download remained blocked in the prior delivery investigation. This review makes no claim of successful remote PNG publication; the agreed local commit/bundle and material Library handoff are separate delivery actions owned by the parent.
