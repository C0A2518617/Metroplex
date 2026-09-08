# Metroplex Model Workbench authoring rules

Create source command batches in `commands/`; never hand-edit generated
`.massetproj`, `.mplxasset`, OBJ, MTL, preview, or report files.

Use only Asset Commands version 1 and the supported object kinds `box`, `plane`,
`cylinder`, and `imported_mesh`. Prefer the three primitives. An imported mesh
must use a safe path below the selected Metroplex `assets_source` directory and
portable preview currently supports OBJ only.

Every finished model must pass `python3 workbench.py validate` without errors,
then pass the native Metroplex Asset CLI on Windows before it is proposed for
the game. Treat portable OBJ output as an authoring preview, not proof of the
DX12 result.

For Japanese growable buildings:

- Local `+Z` is the road-facing front.
- Keep the visible building inside its declared complete lot footprint.
- Put the lowest structural surface at `Y >= 0` unless a deliberate foundation
  is documented.
- Use plausible floor heights: 2.7-3.4 m for housing, 3.0-4.5 m for commercial
  and offices, and purpose-specific industrial heights.
- Give the front a readable entrance, canopy, shopfront, loading bay, or other
  use-specific cue. Do not make all four faces identical when viewed nearby.
- Use restrained Japanese roof, facade, window, balcony, sign, service-equipment,
  fence, and setback patterns. Avoid arbitrary futuristic crowns and oversized
  blank podiums unless the brief calls for them.
- Target at most 32 objects, 128 primitive instances, 8 materials, and 20,000
  preview triangles per asset even though engine hard limits are higher.
- Reuse textures listed by `assets_source/textures/buildings/textures.manifest`.
  When the full checkout is unavailable, use the bundled
  `catalogs/building-textures.json` snapshot. Do not invent filenames or omit
  provenance.

Name objects and materials descriptively in English so validation reports stay
searchable. Model names may be Japanese. Keep stable explicit UUIDs after a
model has been reviewed; `workbench.py new` supplies one.
