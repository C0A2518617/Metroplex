# Utility authoring projects and runtime ownership

These twelve `.massetproj` files are editable Asset Builder sources, **not an
implicit utility-facility catalogue**. Packaging a project alone does not
register it in the placement UI. Live adoption is explicit in the table below.

| Project | Current adoption |
|---|---|
| oil_power_plant | Reference project; live OilPowerPlant is procedural |
| water_tower | Reference project; live WaterPlant is a distribution water tower |
| sewage_treatment_plant | Reference project; live SewagePlant is procedural |
| landfill | Reference project; live Landfill is procedural |
| waste_incinerator | Reference project; live WasteIncinerator is procedural |
| mega_solar | Live `MegaSolar` power facility; this project is compiled once and reused by preview and committed rendering |
| wind_turbine | Live `WindTurbine` power facility; the project is the only geometry source |
| large_wind_turbine | Live `LargeWindTurbine` power facility; the project is the only geometry source |
| coal_power_plant, nuclear_power_plant | Authoring/gallery only; no matching UtilityFacilityKind placement |
| water_pump_station, sewage_pump_station | Authoring/gallery only; not replacements for WaterPlant/SewagePlant |

The live route is `ui::UtilityFacilityKind` → authoritative facility placement →
`engine/graphics/utility_facility_render.cpp::build_utility_facility_mesh`.
The placement preview calls this same builder, changing tint only. PocketPark
and StationPlaza also belong to that runtime builder and have no project here.

Quality changes for procedural facilities currently belong in that live builder.
Mega Solar and both wind turbines are exceptions: each `.massetproj` is its
single geometry source and the live builder only grounds, transforms and
preview-tints the compiled mesh.
This avoids maintaining the same geometry twice. Existing projects remain intact for editing and
inspection, without publishing copies into the growable-building catalogue.
Any future project adoption must explicitly replace the live route, preserve
placement/terrain/preview contracts, and retire its old procedural geometry in
the same change. The growable published-asset loader does not by itself provide
a utility-facility adoption contract.

Reproducible separate captures: `scripts/capture_model_quality.ps1 -Kinds project`
for all twelve sources; `-Kinds utility` for the seven procedural facility kinds.
The adopted sources use `utility-solar`, `utility-wind`, and
`utility-wind-large` deterministic game-render capture modes.
配置可能な施設は `docs/01_GAME_DESIGN.md`。オーサ対ライブの境界は `docs/03_CONTENT_VISUAL.md`。
