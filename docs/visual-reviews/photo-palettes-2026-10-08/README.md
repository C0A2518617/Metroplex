# Photo-house palette review

Implementation checkpoint: `5f802591978ca7f32dc1d661fb5cedcc0d74ddce`.
These are Blender Cycles CPU views of exported production meshes, including
resolved appearances and shared lot props. Windows / DX12 acceptance is unrun.

- [37 — Broad Charcoal Deck House](house-37-palettes-cpu.jpg)
- [1 — Raised Entry Charcoal House](house-1-palettes-cpu.jpg)
- [38 — White Loggia Charcoal House](house-38-palettes-cpu.jpg)
- [43 — Lantern Gable House](house-43-palettes-cpu.jpg)
- [Same-camera street comparison](palette-street-comparison-cpu.jpg)

Each palette uses the same camera, metre framing, light and geometry; there is
no renderer-side recoloring. House 37's outermost lot corners touch the existing
review frame, while its full house, entrance, deck and parking remain visible.
The authoring rationale, weights and compatibility rules are documented in
[photo_detached_palettes.md](../../photo_detached_palettes.md).

All five sheets were inspected at their actual pixels. The variants remain
distinct and restrained; house38's white loggia and house43's warm glazing stay
fixed. The street uses the same eight positions in both views, with sequential
saved seeds 1–8 for the mixed row, rather than balancing its colors by hand.
All eight lots fit the street frame. It is a controlled comparison fixture,
not evidence of a citywide district generator or exact small-sample quotas.

The exporter produced all 39 per-palette Near/Compact/Far meshes and the two
combined street meshes. [Palette/seed manifest](palettes.json) and
[render evidence](palette-preview-evidence.json) record the mesh, texture,
render and sheet hashes, camera definitions and renderer limitations.
Individual PNGs and meshes can be reproduced using the commands in the
implementation document; the five review sheets are committed as exact
ordinary-Git exceptions. Game asset LFS rules are unchanged.

Verification:

- [Focused run](ctest-focused.log): all seven tests pass.
- [Palette review](review.log): 13 palettes, 80,000 seeds, maximum frequency
  deviation 0.365 percentage points; protected materials, LOD geometry/UV,
  save/reload, rotation, cache isolation and original charcoal equivalence pass.
- [Catalog archive check](catalog-sanity.log) and
  [baseline hashes](baseline-catalog-hashes.txt): all 78 untouched assets and
  exact revision-1/2 compatibility preserved, including houses44/81.
- [CPU build summary](build-summary.txt): all 161 selected executables built.
- [Full CTest log](ctest-aggregate.log): **165 passed, 13 failed, 1 unrun / 179**.
  [Baseline comparison](aggregate-comparison.json) confirms the same 13 failures
  and unrun test as `060a1a9`; only the new passing palette test was added.

Native Windows `web-ui-release`, interactive placement and DX12 acceptance are
unrun. These CPU renders do not reproduce DX12 reflections or postprocessing.
The existing aggregate failures have not been repaired or represented as passes.

Library upload failed before preparation because the hosted transfer service
could not be reached; no Library files were created. The Git paths above are the
review deliverables. Independent parent image/source acceptance is pending at
this evidence checkpoint.
