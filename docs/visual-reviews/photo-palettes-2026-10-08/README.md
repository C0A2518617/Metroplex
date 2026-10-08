# Photo-house palette review

Implementation checkpoint: `5f802591978ca7f32dc1d661fb5cedcc0d74ddce`.
These are Blender Cycles CPU views of exported production meshes, including
resolved appearances and shared lot props. Windows / DX12 acceptance is unrun.

The first sheet is available for early review while the remaining renders and
aggregate verification finish:

- [37 — Broad Charcoal Deck House](house-37-palettes-cpu.jpg)

Each palette uses the same camera, metre framing, light and geometry; there is
no renderer-side recoloring. House 37's outermost lot corners touch the existing
review frame, while its full house, entrance, deck and parking remain visible.
The authoring rationale, weights and compatibility rules are documented in
[photo_detached_palettes.md](../../photo_detached_palettes.md).
