# Facility model rebuild — 2026-09-20

Scope is the 28 facility rows marked `n` in the existing audit CSV. The original
CSV and PNGs are evidence and are not edited. Project mega solar and runtime
pocket park are retained. No simulation IDs, capacity or placement footprints
are changed. This is implementation coverage, not a reassignment of audit grades.

## Delivered geometry

| Audit row | Physical reconstruction |
|---|---|
| projects/00_coal_power_plant | Separate boiler/turbine buildings, recessed bays and roof plant, coal cells/heaps, supported conveyor gallery, scrubbers, stack access, fan banks, insulated transformer bushings |
| projects/01_nuclear_power_plant | Containment shell/dome, turbine and auxiliary blocks, coastal cooling banks, water manifold, emergency diesel and security entrance |
| projects/03_wind_turbine | Tapered tower, 60 airfoil sections across three blades, hub/nacelle/grille, real tower entry and grid transformer |
| projects/04_water_pump_station | Intake water/channel/screens, pump motors and suction/discharge pipes, valve handwheels, guarded access decks/ladders, pump/control halls |
| projects/05_sewage_pump_station | Sealed wet well and removable covers, pump hall, lifting gantry, force main/valves, connected odour extraction and scrubber |
| projects/06_oil_power_plant | Four seam-detailed tanks, ladders/vents, bunds, supported fuel header, turbine house, radiators, exhaust and transformer |
| projects/07_water_tower | Footings, columns within bearing ring, X bracing on four sides, full-height ladder/landings, riser and connected pump house |
| projects/08_sewage_treatment_plant | Water-filled clarifiers with scraper bridges/guards, aeration decks, blower hall, digesters, gas line and covered sludge loading |
| projects/09_landfill | Terraced compacted waste, gas wells, lined leachate pond/tank, weighbridge/ramp, office and sorting skips |
| projects/10_waste_incinerator | Individual tipping/shutter bays, column-supported receiving canopy, boiler/scrubber/stack, ash treatment/loading and duct rack |
| projects/11_large_wind_turbine | Separate 124 m turbine assembly: tapered tower, proportioned nacelle/hub, 40 m blades, hardstand and switch equipment |
| runtime_utility/00_water_plant | Same corrected supported reservoir assembly as project water tower; neutral tank/yard materials |
| runtime_utility/01_sewage_plant | Same complete treatment process assembly as project treatment plant |
| runtime_utility/02_oil_power_plant | Same complete fuel/generation assembly as project oil plant |
| runtime_utility/03_landfill | Same terraced waste, extraction, leachate and weighing assembly as project landfill |
| runtime_utility/04_waste_incinerator | Same complete receiving/combustion/flue/ash assembly as project incinerator |
| runtime_utility/06_station_plaza | Walkable paved forecourt, tactile route, column/beam roof shelter, backed benches, planter islands and shared detailed trees |
| runtime_utility/07_mega_solar | Null-asset fallback now contains 56 framed, tilted, cell-divided modules with ground-connected supports and inverter cabinets |
| runtime_utility/08_wind_turbine | Null-asset fallback uses the same actual turbine assembly as the project |
| runtime_utility/09_large_wind_turbine | Null-asset fallback uses the same actual large turbine assembly as the project |
| civic/00_fire_standard | Two appliance bays, concrete transfer slab/upper office, separate public genkan, restrained tiled administration and hose tower |
| civic/01_police_standard | Compact two-storey neighbourhood koban, low public entrance, glazed street counter, notice board, red lamp and staff cycle shelter |
| civic/02_healthcare_standard | Two-storey clinic, separate glazed waiting wing, accessible covered entrance, emergency canopy, service oxygen/generator area |
| civic/03_education_standard | Three-storey Japanese school, emergency balconies, genkan, separate gabled gym, dirt exercise yard, gate, clock and washbasin |
| civic/04_fire_major | Four appliance bays, two upper administration floors, taller separate administration core and 17.7 m drill tower |
| civic/05_police_major | Five-storey police station, separate stair core, secure garages and roof communications equipment/mast |
| civic/06_healthcare_major | Two-storey outpatient podium, setback five-storey inpatient tower, seven-storey service core, roof plant and separate emergency access |
| civic/07_education_major | Five-storey classroom wing, taller stair block/gym and additional emergency balcony levels, keeping the school campus footprint |

## Root causes fixed

The renewable runtime switch previously appended the authored project only when
`authored_model` was non-null; otherwise it returned just a concrete/grass site
slab. That explains the white solar and bare grass turbine specimens. The
runtime now has physical fallback models as well as the authored placement path.

The previous civic renderer did not inspect `CivicFacility::archetype`, so the
four major facilities duplicated the four standard buildings. Both archetypes
now select distinct functional building compositions.

## Reproducibility and checks

`tools/utility_detail_models.py` is the shared source for rejected project
assemblies and the generated `engine/graphics/utility_authored_details.h`.
`tools/generate_utility_asset_projects.py --runtime-header ...` refreshes both.
Pass `--only` for each rejected slug so the approved solar project is retained.

The eleven editor projects compile successfully through the web-ui-release
asset CLI. They contain 152–757 physical parts per project, represented by
122–236 native objects/arrays, and 4,392–21,992 triangles. The generator respects
the existing editor limits of 512 objects and 100,000 preview vertices.

`python3 tools/verify_utility_assemblies.py` checks every transformed primitive
and array instance for finite coordinates, unchanged footprint bounds, no
below-ground parts, unique names, tower-column/ring attachment and three-blade
coverage. All eleven assemblies pass.

MSVC `/Zs /std:c++20 /W4 /WX` passes for both renderers and their test sources.
The C++ tests retain rotated-slope, isolated terrain spike/pit, determinism and
preview/committed geometry checks. They also test all eight civic compositions
and the three null-asset renewable fallbacks. Full web-ui-release build, actual
test execution and updated visual capture are coordinated by the parent task.

After the parent's successful shared build, the utility suite passed. The civic
suite also passes in an independent executable linked read-only against that
library after replacing the initial one-size budget with per-composition caps.
Measured standard/major vertex counts are fire 8,108/12,156, police
6,178/16,450, healthcare 11,264/25,836 and education 13,844/20,276. The largest
hospital is bounded at 27,000 vertices and 46,000 indices (actual 43,482 indices).
All eight retain finite geometry, fixed footprint, ground contact, authored
materials, distinct massing and identical preview geometry. Civic identity
boards use the coordinated Japanese label slots 82–87 on physical front faces.
