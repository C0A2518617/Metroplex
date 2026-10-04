# Rooftop equipment appearance and LOD

Generated equipment keeps one permanent box core (24 vertices, 12 triangles),
or an eight-sided tank. The core remains in CompactBase and ordinary base
geometry. Near detail adds raised louver strips and vents without another
overlapping equipment volume. Authored roof structures remain authored.

Texture source: `assets_source/textures/buildings/rooftop_equipment_atlas_01.png`.
The adjacent prompt records the Sol ImageGen source. This is an authored detail
atlas, not a measured high-poly-to-low-poly projection bake. Its 512-square,
opaque 2-by-2 panels contain louvers, a fan, tank seams and cabinet hardware.
The Sol source remains in manifest slot118 as an art reference. The reproducible
projection bake in slot119 supplies the runtime core texture. Run
`python3 scripts/bake_rooftop_equipment.py` to rebuild the512px atlas from744
reference triangles. The script retains the exact source OBJ and projects
raised louvers, pitched fan blades, grille bars, tank bolts and cabinet hardware
through a depth buffer with fixed studio lighting. No third-party package is
needed. The box UV helper maps panels
inside a four-pixel gutter; texture loading generates the distance mip chain.
Large equipment dimensions and placement remain geometry, so the atlas cannot
change the skyline or float away from the structural roof.

To update appearance, edit the reference geometry in the bake script; retain
the quadrant convention, opaque pixels and manifest slots. The Sol prompt is
available for subsequent art-reference iterations. Check the rooftop equipment CPU contract and capture both Near and Mid
views after the required web-ui-release build. Building-specific facade and
interior projection bakes are outside this equipment pipeline. Far retains the
equipment silhouette in the combined CompactBase geometry, avoiding a separate
billboard whose silhouette would diverge when the camera rotates.

Inspector UltraNear/Near detail densities affect optional parcel props and
raised equipment detail only. They are immutable values in each async request;
permanent ground and equipment cores retain their layout across band changes.
