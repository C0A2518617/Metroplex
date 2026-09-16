# Metroplex Visual Style

## Target

Metroplex is a readable low-poly metropolitan world: dark, restrained UI with a
cyan accent over a muted city palette. The simulation remains the source of
truth; visual systems expose it through paged terrain, roads, buildings and
service overlays.

## Palette

- Land: muted grass green, earth brown and cool gray rock.
- Water: darker blue with a distinct shoreline edge. Ocean, lake, and river
  surfaces use separate lit colors, fresnel, and close-up procedural ripple;
  dry land never borrows shore color from a missing water plane.
- Roads: charcoal asphalt, lighter curbs and restrained lane markings.
- Residential: warm gray, beige, muted brick and pale concrete.
- Commercial: gray, dark glass, beige and brick.
- Industrial: gray metal, faded white and muted brown.
- UI: dark navy panels, cyan borders and high-contrast readable labels.

## Building language

Buildings use procedural low-poly geometry with a readable wall/roof/window
silhouette. Facades repeat floor, window and wall-gap modules; windows are
never stretched over the entire building. Deterministic variation changes
footprint, floors, roof, material, facade and small attachments by BuildingId.

## World and lighting

Terrain shading is procedural: slope, altitude, shoreline proximity and
large-scale noise classify grass, soil, rock and shore so the heightfield reads
as a planning board rather than a flat green field. A fixed sun direction and
hemisphere contribution keep slopes, roofs and facade planes legible. A
dark-to-light blue atmospheric background and bounded distance fog prevent the
horizon from becoming a black void.

## Forbidden patterns

Release/Demo must not show magenta checker materials, neon-blue land, identical
cube buildings, floating buildings, stretched window sheets, implausibly thin
roads, rainbow tinting or UI that obscures the city view.

