# Asset Art Guide

World coordinates use X/Z on the ground plane and Y for height. One world unit is the shared reference unit; road and parcel systems use their configured widths, while buildings specify `footprint_width`, `footprint_depth`, `height`, `floor_height` and `world_scale` in `BuildingArchetype`.

Use reusable shape families (`Rectangle`, `LShape`, `Stepped`, `PodiumTower`, `TwinBlock`, `ShallowWarehouse`, `PitchedHouse`) with a roof and facade family. Residential assets should read as detached/row/low/mid/high density; commercial assets emphasize storefront or office grids; industrial assets use shallow, wide footprints and sparse windows; mixed-use assets differentiate the ground floor.

Textures are tileable 256² source materials where possible. Keep UV scale in world units through material `texels_per_meter`; do not bake directional lighting into BaseColor. Missing Normal/ORM/Emissive maps resolve to runtime fallbacks, so a BaseColor-only asset remains valid.

Naming examples: `res_low_house_01`, `res_mid_apartment_01`, `com_mid_office_01`, `ind_warehouse_01`, `mix_mid_01`. Attachments use the deterministic mask on the archetype and should be reduced or omitted for Medium/Far LODs.
