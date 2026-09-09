# Asset Builder contract

`assets::AssetDocument` is the editable form. A document has a stable 128-bit UUID and is published as an `(id, revision)` reference; published revisions are immutable. Mesh references accept glTF/GLB, OBJ and FBX without embedding an importer. Material slots carry texture, reflection, roughness, emission, alpha mode/cutoff and double-sided intent, while transforms and preview/provenance remain data-driven. Schema v4 added optional growable-building metadata: use, density, level, complete lot footprint, road frontage, bounded uniform scale and theme. Schema v5 adds `Opaque` / `Mask` material authoring. `Mask` performs depth-writing alpha test and is the correct mode for chain-link fence planes; it does not use sorted alpha blending. Simulation capacity and economics are not duplicated in the visual document.

The versioned text artifact is written through a temporary file and rename. Loading validates into a temporary document, so malformed input cannot mutate the caller's state. `AssetRevisionCatalog` is an in-memory immutable revision catalog; `PublishedAssetCatalog` is the filesystem-backed catalog that writes and reloads `.mplxasset` runtime files. Payload v5 retains alpha-test metadata and continues to decode v1-v4. `publish_initial_revision` is explicitly a convenience for a fresh in-memory catalog and starts at revision 1. OBJ is currently preview-imported and can be displayed, while glTF/GLB/FBX are metadata/path contracts only; runtime importers for those formats are not implemented. Manual `Place Built` remains render-only and is not integrated into World Save. Parcel-building companion save v2 separately persists growable Asset revision bindings and accepts v1 saves without bindings.

Twelve editable utility starter projects are shipped below `assets_source/projects/utilities`: coal, oil and nuclear power, mega-solar, regular and large wind, water tower/pump, sewage pump/treatment, landfill and incinerator. They are generated transactionally by `tools/generate_utility_asset_projects.py`, use `iron_plate`, and use the masked `iron_fence` material where a perimeter is present. Packaged projects are listed in Asset Builder and user drafts with the same UUID override them.

`mega_solar.massetproj` is also a live utility model. Normal play compiles the
shipped project once, then uses the same immutable local-space mesh for placement
preview and committed facilities. The utility runtime owns only grounding,
rotation, preview tint, power capacity and save state; there is no procedural
duplicate of the solar geometry.

`wind_turbine.massetproj` and `large_wind_turbine.massetproj` use the same live
adoption contract. The regular model is the checked-in 43.5 m turbine. The
large model is a distinct 124 m Asset Builder source with a three-stage tower,
40 m-class blades, nacelle cooling grille, switchgear, crane hardstand, road-side
access track and emissive red aviation beacon. Runtime adds no duplicate wind
geometry; it owns grounding, rotation, preview tint, capacity and save state.
