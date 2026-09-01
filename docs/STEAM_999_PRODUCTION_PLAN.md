# Steam 9.99 USD Production Plan

Metroplex reaches the 9.99 USD product bar by selling one legible fantasy:
build a Japanese city whose form is created by rail, then watch and travel
through the result.  Population is simulation state; the visual gate judges
urban structure, activity, and presentation rather than a transient counter.

## Execution result (2026-08-29)

- Phase 1 is complete: the deterministic city has six readable districts,
  reserved parks/schools/yards/vacant land, an irregular edge, a connected
  656-segment road hierarchy with sparse local-street superblocks, and a
  three-station diagonal rail axis. Only four authored streets cross the rail;
  local roads otherwise stop outside its physical right-of-way.
- Phase 2 is complete: the fixture contains 1,089 buildings with narrow
  residential frontage, two-row low-rise fabric, district-dependent density,
  and 43 growable silhouette families. Large dark facade slabs and
  junction-floor colour wedges have been removed.
- Phase 3 implementation is complete. The rail corridor is now one connected
  centreline ribbon with crossings and three stations; central station uses a
  warm platform/plaza palette and a tactile pedestrian spine; the four legal
  crossings have road-facing warning marks; industrial lots add 27 broad
  loading aprons, 17 bounded side accesses, and tank, stack and pipe
  silhouettes; night landscape surfaces receive scene lighting; capture-only
  UI/cursor previews are hidden; and a closer hero preset was added. The latest
  deterministic seven-view set is
  `out/store_capture/suite_v190_50k_station_public_realm_final`; every frame is true
  1920x1080.
- A spatial-legality remediation pass is complete. Parcel envelopes now use
  actual neighbouring road widths and setbacks; footprint validation rejects
  road, rail, and building overlap; the diagonal rail reserve admits exactly
  four authored crossings; road-node degree is capped at four; low-value
  crosswalk repetition is suppressed; and dynamic RailNetwork geometry is the
  sole product source for tracks, stations, and trains. Restored stations now
  derive both physical ports and rendering orientation from a centre-connected
  approach, so the shallow-diagonal line no longer crosses east-west platforms.
  The rail right-of-way is now 8 m instead of 11 m; road rendering is rejected
  if its surface or end cap enters that reserve without an authorised crossing;
  decorative lot surfaces are clipped before the fence; and 104 two-sided fence
  spans leave exactly seven deliberate openings at four crossings and three
  stations.
- The central station catchment now has its own local urban frame instead of
  inheriting the world grid. Eight smooth two-lane street spans follow the rail
  at a 20 m offset, connect only to the two bounding authorised collector
  columns, carry six explicit commercial/office frontages, and use six shallow
  8 m transition parcels as the change back to orthogonal blocks. The two
  central parcels form one station-arrival plaza, the next two provide distinct
  bicycle and waiting courts, and the outer two use a longitudinal path with
  irregular planting. The former repeated transverse crossbars are removed.
  All eight diagonal road segments belong to this avenue; no unrelated diagonal
  link or unmodelled visual junction is admitted.
- The traffic-layout complaint remains remediated in the v190 suite: alternate
  local axes are omitted instead of subdividing every 32 m block, major/collector
  spines remain continuous, round cul-de-sac bulbs use shallow bullnose caps,
  and rail-adjacent triangular remnants are separated from the physical rail
  reserve by continuous fencing. The diagonal axis now carries
  catenary, fencing, signals, station entrances, and transverse sleepers. A
  renderer bug that placed sleepers parallel to the track—and therefore made
  them resemble lane dashes—has a regression test.
- Phase 4 was rerun after the traffic-layout and rail-readability remediation.
  `verify_head.bat full` passed 22/22 tests and its automated verification,
  with 197.942 FPS in the playable-city probe, 497.023 FPS steady average, and
  454.927 FPS construction average. Steady and construction-burst 1% lows were
  60.1034 and 53.8115 FPS, respectively; the synchronized construction case
  remains below this plan's 60 FPS target.
- The v190 50K candidate passed `verify_head.bat quick` on 2026-08-29: 22/22
  tests, population 50,408, 1,089 buildings, 656 roads, four authorised and
  zero unauthorised crossings, zero building/road, building/rail, or
  building/building violations, zero road/rail-buffer violations, six active
  adjacent-lot clips, zero landscape-budget rejections, and 58.8475 FPS in the
  short deterministic playable-city probe.
- Product-art follow-up through v241 preserves that spatial contract. The
  current seven-view comparison set is
  `out/store_capture/suite_v241_50k_material_life_final`: the station
  and trains have restrained component-owned night lighting, and all seven
  industrial growables now expose two to four large non-emissive loading doors
  beneath their canopies plus differentiated blue-grey, green-grey and
  aged-zinc long-span roofs. Against v217, the Industrial frame changes 3.893%
  while Hero, Station, Residential and Night remain byte-identical. The
  2026-08-31 mandatory quick gate passes all 22 tests with the same 50,408
  population, 1,089 buildings and 656 roads. The v219 follow-up assigns 17 clean
  industrial cells to their real building footprints, provides 11 continuous
  road-facing accesses and divides every accepted property with one broad rear
  loading/work band. The formal change is confined to 1.909% of the Industrial
  frame; the other six views are byte-identical. Its mandatory quick gate passes
  all 22 tests at population 50,352, 1,089 buildings and 656 roads. The v220
  follow-up divides every one of the 48 central property surfaces at least 7 m
  by 7 m into a frontage and a broad rear use: eight station public-realm
  properties, 28 planted courts and 12 business service courts. These remain
  render-only overlays inside collision-accepted property footprints. Against
  v219, all formal frame deltas stay below 0.73%; its mandatory quick gate passes
  all 22 tests at population 50,408, 1,089 buildings and 656 roads.
  The v233 follow-up removes the remaining central one-material residuals by
  clipping building-owned properties around real mixed-occupancy blockers,
  deriving road-aligned fallback properties from actual frontages, and placing
  12 internally divided parking/rain-garden microcourts in SAT-validated gaps
  of nonrectangular central components. Courts are capped at two per component
  and cannot overlap gameplay parcels, road surfaces, rail reserve or earlier
  authored reuse. Relative to v220, the formal Hero target crop changes 14.723%
  above an 8-level threshold while whole-frame changes remain between 0.871%
  and 5.531% across all seven views. The mandatory quick gate passes all 22
  tests at population 50,408, 1,089 buildings and 656 roads at 59.135 FPS.
  The v238 follow-up replaces the short box-marker rolling stock with a generic
  Tokyo-area 20 m-class commuter EMU shared by service and generated-train
  visuals. The three-car store-capture formation has four-door sides, explicit
  windows and cab glazing, bogies and wheel silhouettes, underfloor equipment,
  gangways, roof HVAC, a motor-car pantograph, destination panels and
  directional white/red lamps. Broad shader-cut window bands are removed, so
  the night view emits only the authored panes and lamps. Station is reframed
  to contain the whole formation. Relative to v233, Residential and Industrial
  remain byte-identical and the other non-Station changes are confined to the
  train footprint. The mandatory quick gate passes all 22 tests at population
  50,408, 1,089 buildings and 656 roads at 59.526 FPS.
  The v239 follow-up adds high-quality eight-sample reprojection TAA with
  ping-pong HDR history, neighborhood clamping, reactive weighting, depth-edge
  rejection and camera-discontinuity reset. HDR-authored night lights feed
  half- and quarter-resolution bloom scales; contact AO and a restrained
  daylight/night split tone complete the pass. Two independent Station
  captures are byte-identical. Relative to v238, the seven formal frames change
  4.765-9.890% of pixels above an eight-level threshold at only 2.198-3.221 RGB
  mean absolute error, and visual review finds no ghosting, lost rail/fence
  detail, black contact outline or bloom washout. The mandatory quick gate
  passes all 22 tests at population 50,408, 1,089 buildings and 656 roads at
  59.057 FPS, a 0.8% cost from v238.
  The v240 follow-up adds focal-district-relative aerial perspective after AO
  and before ACES. Day and night use separate restrained atmosphere colors,
  and close product subjects stay below the depth threshold. Against v239, the
  over-two-level change is 17.605% in Overview and 13.430% in Rail, while it is
  only 1.824% in Station, 2.939% in Hero and 0.813% in Night. All seven views
  retain foreground contrast, railway detail and controlled night lighting.
  The mandatory quick gate passes all 22 tests at population 50,352, 1,089
  buildings and 656 roads at 62.651 FPS.
  The v241 follow-up adds normalized parcel-patch UVs, use-correlated ground
  families and wide-view macro variation; building palettes now correlate by
  64 m district and R/C/I/O use. Common residential and business growables gain
  readable doors, canopies and entrance glass, parcel people/parking respond to
  real occupancy, and legacy night windows select stable room cells by use and
  time instead of lighting an entire facade. The six unchanged-camera frames
  change 16.984-23.760% above two levels but only 0.306-4.274% above eight. Hero
  is deliberately tightened around the station and arriving train and changes
  90.392% above two levels; two independent Hero captures are byte-identical.
  All seven pass visual review without new overlaps, zone-color noise or bloom
  contamination. The mandatory quick gate passes all 22 tests at population
  50,408, 1,089 buildings and 656 roads at 58.492 FPS.

The spatial/topological and traffic-layout failures reported for the earlier
hero frame are fixed:
the current deterministic metrics report zero forbidden overlaps and zero
unauthorised rail crossings, and the v190 images no longer show the
cross-axis station knot or the dense 32 m all-grid street pattern. The current
no-UI seven-view set passes its 9.99 USD visual and spatial gates; final store
submission still needs a representative gameplay/WebView UI frame. The central
station and industrial property grammar are
now readable in their dedicated views, and the industrial image differs from
v181 across 36,635 pixels (1.7667%). Close building facades and ground floors
remain deliberately low-poly, but v241 breaks up pale material repetition and
uses the station/train as a clear Hero subject. The rectangular fixture edge is
kept out of the tighter product views and softened by the established perimeter
land-use transition in wide views. The v218 industrial-building pass resolves the most obvious
  pale-roof and anonymous-frontage repetition. The v219 ownership/work-band pass
  resolves the clean industrial substrate cells, v220 divides the large central
  property substrates, and v233 resolves their mixed-occupancy and irregular
  residual gaps with tested ownership, collision clipping and bounded site uses.
  The central monotone-surface visual gate now passes. The missing real-gameplay
  UI frame remains before final store submission.

## Phase 1: rail-formed urban structure

- Generate rail and stations as primary formation axes.
- Replace the complete rectangular road grid with a connected hierarchy that
  includes omitted local links, diagonal/curved arterials, and irregular edges.
- Reserve continuous rail, river, school, park, yard, and vacant corridors
  before parcel formation.
- Keep station front, CBD, subcentre, residential, industrial, and suburban
  districts readable from the metropolitan camera.

Gate: the road graph is connected but not a complete grid; three stations are
connected; the active urban edge is irregular; every district and open-space
family is represented; the deterministic 50K state gate passes.

## Phase 2: parcel and building silhouette

- Mix narrow frontage lots, consolidated commercial/industrial lots, setbacks,
  orientations, and roof directions by district.
- Make low-rise buildings the majority and confine high-rise clusters to the
  station/CBD/subcentre catchments.
- Add recognisable pitched, hipped, sawtooth, stepped, and setback roof/mass
  families without adding a new asset format or exceeding material budgets.

Gate: no footprint repeats more than twice; high-rises remain below five per
cent of buildable parcels; roof-only silhouettes separate residential,
commercial, industrial, and office families in the fixed aerial capture.

## Phase 3: activity and store presentation

- Keep trains, road traffic, bicycles, and pedestrians visible in appropriate
  camera bands, with density tied to stations, schools, and commercial streets.
- Finish contact shadows, aerial haze, palette separation, and city/nature
  boundaries while retaining the low-cost art direction.
- Provide deterministic 1920x1080 product captures with clean UI state and
  overview, station, residential, industrial, rail, and night presets.

Gate: the store capture never exposes the rectangular fixture edge, clipped UI,
tutorials, or notification spam; rail and visible movement appear together.

## Phase 4: product gate

- Run complete `web-ui-release` tests, deterministic state checks, visual
  captures, performance benchmarks, and a short real-UI review.
- Compare overview and close shots independently against the reference goals.
- Reject a candidate if a five-second review cannot identify Japan, the rail
  axis, the centre, residential fabric, and an industrial/outer district.

Gate: all tests pass, geometry caps hold, average performance exceeds 60 FPS at
1080p, construction-burst 1% low targets 60 FPS, and the final store images are
credible at 9.99 USD without explanatory text.

## Ownership

- Urban topology and landscape: city graph, rail reserve, outer boundary.
- Buildings: footprint families, roof/mass silhouettes, density selection.
- Road/infrastructure: hierarchy, markings, rail crossings, LOD.
- Building props: facade/roof services correlated by use and density.
- Street/life: vehicles, bicycles, pedestrians, parking, parcel-edge activity.

No two production groups edit the same implementation file concurrently.
