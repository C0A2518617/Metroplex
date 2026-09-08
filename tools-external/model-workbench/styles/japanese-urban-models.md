# Japanese urban model review guide

Use this guide after structural validation. It is a visual direction checklist,
not a reason to add geometry that is invisible at normal gameplay distance.

## Readable silhouette

- Give the building a clear street side. Metroplex treats local `+Z` as the road
  frontage; put the entrance, shopfront, loading door, porch, or canopy there.
- Keep each floor close to a believable 2.7–3.5 m height. Deliberate industrial
  halls, stations, and public lobbies may be taller.
- Break a large blank block with a setback, balcony band, eave, service core, or
  roof equipment. Prefer a few strong shapes over rows of tiny parts.
- Keep the lowest geometry at `Y = 0`. Include a paved apron or compact yard in
  the lot when exposed terrain would look implausible.

## Japanese cues

- Detached housing: modest eaves, compact frontage, visible entrance, outdoor
  equipment, balcony or veranda, and restrained exterior colors.
- Apartments: repetitive balcony rhythm, exterior corridors or stair cores,
  rooftop tanks/equipment, and a clear ground-floor entrance.
- Shops and offices: narrow frontage modules, awning/sign band, recessed entry,
  external HVAC or service details, and mixed but restrained materials.
- Industry: fenced or paved yards, shutters/loading doors, tanks or ducts, roof
  vents, and an explicit vehicle/service side.
- Utilities and stations: recognizable function from silhouette first; railings,
  wires, lamps, signs, and machinery are supporting detail.

Avoid generic North American suburban roof proportions, oversized lawns, blank
monolithic façades, and details too small to survive the game's normal camera.

## Performance targets

The portable validator warns above these production targets:

- 32 authored objects
- 128 expanded primitive instances
- 8 materials
- 20,000 estimated triangles

Arrays are preferred for repeated windows, posts, vents, and railings. Reuse
existing textures from `assets_source/textures/buildings/textures.manifest`.
Texture names must resolve through that manifest and source/license provenance
must remain traceable.

## Acceptance views

Review the model from the normal isometric camera, street level, directly above,
and with the road-front side facing the viewer. Check grounding, lot overflow,
roof shape, repeated-detail spacing, texture scale, masked surfaces, and whether
the function remains recognizable when the model occupies about 100 pixels.
