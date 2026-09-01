# Metroplex Development Handoff

This file is the operational starting point for a fresh Codex conversation.
Read it before choosing work from `metroplex_tasks.md`.

## First five minutes

1. Read `AGENTS.md` instructions supplied by the workspace/session.
2. Run `git status --short`, `git branch --show-current`, and `git log -5 --oneline`.
3. Do not delete, replace, or commit unrelated untracked user files.
4. Run `verify_head.bat quick` before changing code.
5. Read the relevant subsystem document under `docs/` before implementation.

The active development branch at handoff is `codex/asset-builder-phase1`. The
last pre-handoff feature milestone is `0d204aa` (`Add playable 50000-person
sandbox`). Always trust Git for the actual current commit.

## Non-negotiable repository rules

- Use `python3`, not `python`.
- Every Metroplex product build uses the `web-ui-release` CMake preset.
- C++ owns authoritative simulation and saved state. WebView JavaScript owns
  presentation and transient panel state; it must not invent simulation truth.
- Preserve user changes and untracked files. Stage only files belonging to the
  current task.
- Prefer `rg` / `rg --files` for repository search and `apply_patch` for edits.
- Avoid long Computer Use sessions. Use CTest, deterministic commands, text or
  JSON artifacts, and a small number of fixed-camera DX12 screenshots.

## Canonical commands

```bat
build.bat                 rem build every web-ui-release target and verify UI
build.bat test            rem build plus all CTests
build.bat run             rem build and launch normal play
build.bat run 50000       rem build and launch the playable 50K city
build.bat run 200000      rem build and launch the playable 200K regional city
build.bat run 1000000     rem build and launch the playable 1M metropolis
verify_head.bat quick     rem canonical fresh-conversation baseline
verify_head.bat visual    rem quick plus building noon/midnight captures
verify_head.bat full      rem visual plus steady/burst 50K benchmarks
```

Verification artifacts are written below `out\verification\latest`. A passing
`summary.json` records the exact branch, commit, command, fixture state, and
render performance. Existing specialized shortcuts remain available:

```bat
scripts\play_city_50000.bat
scripts\benchmark_city_50000.bat --no-pause
scripts\play_city_200000.bat
scripts\benchmark_city_200000.bat --no-pause
scripts\capture_playable_city_200k_store.bat
scripts\capture_playable_city_200k_ui.bat
scripts\capture_building_visuals.bat --no-pause
scripts\capture_japan_night.bat --no-pause
scripts\capture_playable_city_store.bat
scripts\capture_playable_city_store_suite.bat
scripts\capture_playable_city_edge_suite.bat
```

## Current architecture and fixtures

- Product UI is WebView2, including the pause menu and Japanese/English locale.
- Ordinary parcel development now evaluates permits once per real-time second
  at x1, starts at most two buildings per permit pass, and uses 20/40/75-second
  low/medium/high-density construction durations. The existing 16-step proxy
  therefore reads as construction instead of an instant building swap. Old
  saves using the former 1-tick cadence and 32/64/96-tick durations migrate to
  the new defaults, including projects already under construction.
- Statistics has a Construction Activity view backed by authoritative monthly
  history: cumulative starts and completions are saved, the Web UI derives
  monthly flows, and work in progress remains a stock series. Chronology
  section v5 appends those three metrics while preserving v1-v4 indices.
  Dynamic chart labels, legends, tooltips, summaries, scales, and comparison
  text are passed through the selected locale rather than leaving mixed
  Japanese/English fragments after a language change.
- Advisor and News Feed presentation separates the administrative and resident
  voices. Nine live condition families have normal plus three worsening
  editorial stages and recovery copy. WebView snapshots include native
  severity as `tone`, so Notice and Warning can use different wording even
  though both use the Important visual tier. Advisor causes, actions,
  navigation targets, cooldowns and deterministic IDs remain intact.
- `--borderless` fills the primary monitor without window chrome. `PrintScreen`
  writes an internal 1920x1080 DX12 + transparent-WebView composite below
  `out/screenshots`, excluding the desktop cursor and external notifications.
  `--ui-screenshot=<png>` performs the same capture automatically and exits;
  `scripts/capture_playable_city_200k_ui.bat` is the 200K entry point.
- Save files live in `%LOCALAPPDATA%\Metroplex\saves\cities\<city-id>\`.
  Each new city receives a stable opaque ID so city renames and duplicate map
  names cannot collide. `city.mplxsave` is the one player-requested normal save;
  `autosave_0..2.mplxsave` are three rotating recovery generations. Title and
  pause-menu Load group these entries by visible city name and no longer expose
  Manual / Quick / Autosave as three global slots. Pre-library
  `manual.mplxsave`, `quick.mplxsave`, and `autosave.mplxsave` files remain
  readable as legacy imports; the first normal save or autosave after loading
  moves that city into its stable-ID library without deleting the old file.
  Loading still uses transactional validation, `.bak` recovery, catalog-ID
  resolution (never an arbitrary UI path), and the common authoritative restore
  path. Construction Assist also has a global,
  transient Anarchy toggle: road access, collision, terrain/water and rail
  topology placement rules can be ignored, while queued capital spending is
  deducted from available cash and minimum finite/non-zero geometry remains
  mandatory. New Game and Load reset Anarchy to off.
- `--play-city=50000` is a playable mixed-use sandbox with migration, WebView,
  starter services, a district-driven production fixture (currently 1,089
  buildings plus 217 reserved open-space parcels), 34,000 job slots, and a
  three-station shallow-diagonal rail axis. The latest quick state probe reports
  population 50,352 on seed 5567949226808200280. The fixture gate
  additionally requires zero building/road, building/rail, and
  building/building footprint violations; exactly four authorised rail
  crossings; zero unauthorised crossings; zero road-surface/end-cap entries
  into the rail right-of-way; and road-node degree at most four. The product
  landscape gate also requires a continuous two-sided rail boundary with only
  seven openings (four crossings plus three stations) and active clipping of
  rail-adjacent decorative lot surfaces.
- `--play-city=200000` is a separate regional-city fixture rather than a
  relabelled 50K scene: 32x32 blocks, nine simulation chunks, 1,822 completed
  buildings, 1,386 road segments, 13 high-rises, 366 open-space parcels,
  200,000 residential capacity and 136,000 job capacity. A central rail/CBD
  node, two secondary centres, transit mid-rise bands and low-rise outer
  districts provide the visual hierarchy. Its deterministic gate requires all
  six district types, at least 12 high-rises and zero building/road,
  building/rail, building/building, unauthorised-crossing, rail-buffer,
  station-public-realm and peri-urban clearance violations. Playable-fixture
  migration is additionally bounded by completed authored housing city-wide;
  the full fixture therefore remains at 200,000 instead of growing beyond its
  physical capacity during warm-up. `scripts\benchmark_city_200000.bat
  --no-pause` records the canonical evidence in `out/city_200000/steady.txt`;
  after a deterministic headless warm-up, the accepted run reports 396.771
  average FPS, 64.484 1% low, 0.932 ms CPU and 1.590 ms GPU at 1920x1050
  Release/VSync-off.
  The v257 1920x1080 product and QA frames are in
  `out/store_capture/suite_v257_200k_regional_city`; repeated Hero SHA-256 is
  `F04439955B3947B687476862DDF55E0C06F3AA0C2881CF31E7549EE69263587F`.
- `--play-city=1000000` selects the population-scaled metropolitan profile:
  40x40 physical blocks, 16 simulation chunks, 2,916 buildings and 2,023
  roads, rather than reusing the 1,089-building 50K footprint with larger
  capacity numbers. Its residential capacity is exactly 1,000,000 and job
  capacity is 680,000. Central/Station/Subcenter floors, transit-adjacent
  housing, a western rail-led centre and paired consolidated tower frontages
  produce a deterministic three-node 1M density distribution with 30
  high-rises. Road-clearance broad phase now queries the authoritative spatial
  index before the unchanged exact footprint test, and fixture buildings are
  created through the ordinary validation path with one final metric refresh.
  Hero capture wall time fell from about 59 s in v243 to 6.98 s in v244;
  landscape/life construction fell from 49.3 s to 1.34 s and the 1M fixture
  CTest from 58.4 s to 3.14 s. The same legality gates require zero building/road,
  building/rail and building/building conflicts and zero unauthorised
  crossings. Reference Hero and Overview captures are in
  `out/store_capture/suite_v244_1m_spatial_road_queries`; the final 24-frame
  probe is `out/verification/city1m_v244_final.txt` (129.631 FPS in its short
  Release/VSync-off run).
  The latest no-UI Steam lead is v256 at
  `out/store_capture/suite_v256_1m_steam_lead_final/metroplex_1m_steam_lead.bmp`
  (1920x1080, non-UI hash `4410bbe53faf21f2`). It uses a dedicated tighter
  metropolitan camera with Central/rail activity in the near third, the CBD in
  the middle, and the eastern high-rise node behind it. The 1M Central record
  carries 6,000-passenger capacity and scales only the station building,
  platform canopies and signs longitudinally by 1.35; its authoritative
  two-track topology and the road-safe public-realm widths stay unchanged.
  Hero capture services use six trainsets plus a bounded two-vehicle/
  one-pedestrian-per-origin presentation baseline. Metropolitan ownership
  palettes remain use-specific, single-tower central blocks use a warm
  developed-property base, and Hero alone receives a 1.045 exposure multiplier.
  Gameplay, the other capture views and the 50K limits/grade remain neutral.
  The 2026-09-01 mandatory quick gate passed 22/22 tests and the deterministic
  50K probe at population 50,352, 1,089 buildings, 217 open spaces, 34,000 jobs,
  656 roads and 181.241 FPS. No UI source was changed in this pass.
- `--benchmark-city=50000` is a deterministic performance fixture. Do not merge
  its fixed-population semantics with the playable sandbox.
- The built-in growable catalog contains 43 R/C/I/O buildings. Asset creation
  automation is documented in `docs/ASSET_COMMANDS.md`.
- Performance captures and deterministic screenshot modes must not write to the
  player's autosave slot.
- The active visual product program and its pass/reject gates are recorded in
  `docs/STEAM_999_PRODUCTION_PLAN.md`. Phase 1 (urban structure) and Phase 2
  (parcel/building silhouette) pass. Phase 3 implementation and Phase 4
  verification are complete. The deterministic no-UI image set now passes its
  9.99 USD visual and spatial gates; final submission still requires a real
  gameplay/WebView UI frame rather than more fixture-only art work. The latest
  seven-view comparison set is
  `out/store_capture/suite_v241_50k_material_life_final`; it incorporates the
  spatial-legality remediation, a 656-segment sparse superblock hierarchy, an
  8 m rail right-of-way, removal of non-crossing road stubs and angular road
  slabs at that boundary, continuous two-sided fencing with station/crossing
  openings, and clipped rail-adjacent lot surfaces. The central station uses
  one shared spatial layout for its hall, entrance, street plaza and opposite
  landing. Its former independently rotated plaza halves and broad asphalt-like
  park path are replaced by a grass forecourt, one narrow accessible pedestrian
  axis, and one station-owned landing. All station slabs now use a common civil
  elevation with a 10 cm curb above terrain and parcel surfaces; this removes
  the radial z-fighting streaks that previously looked like parking lines.
  Renderer-owned station footprints enter the second-stage landscape occupancy
  map before empty-block reuse, and expanded neighbouring lot surfaces are
  clipped before their paving or markings can enter the public realm. The
  product probe covers eight station public-realm surfaces, six protected
  lattice blocks and one active station-adjacent lot clip, with zero road, rail,
  building or generic-open-space violations. The eight smooth rail-parallel
  street spans remain at a compact 20 m rail offset with six aligned frontages
  and six shallow transition greenways. No diagonal road exists outside that
  station avenue. The deterministic landscape gate also records 104 fence
  spans, seven legal fence openings and six rail-adjacent lot clips. The v201
  pass clips generic district-ground polygons against the physical 8 m railway
  reserve plus the 0.3 m landscape gap. Twenty-six intersecting block surfaces
  retain their useful land-side portions but no longer continue below the
  ballast and rails, removing the exposed grey triangle in the station crop.
  The v202 pass also continues each station-transition lawn from its authored
  8 m public-realm parcel to the exact curved fence boundary. This covers the
  remaining anonymous grey station-front wedge while retaining the narrow
  longitudinal pedestrian path; the added surface is clipped to the 8 m rail
  reserve plus 0.3 m gap instead of expanding the parcel/collision envelope.
  The v203 pass changes only deterministic store-capture composition: Overview
  now frames 68% rather than 84% of the fixture width so the board boundary and
  empty outer surround are no longer visible. Hero frames 24.5% rather than 32%,
  targets the actual curved-rail station at 51.8% fixture depth, uses yaw 0.56
  and a 5 m target height, and is captured at 13:15 for shorter, more legible
  shadows. No city topology, parcels, buildings or landscape geometry changed
  in this composition pass. A rejected station-pocket experiment was fully
  reverted because inserting parcels changed citywide deterministic building
  selection without resolving the target grey block.
  The v204 pass makes omitted central lattice axes visually behave as shared
  property edges rather than fictitious roads. Central property surfaces retain
  a 7 m setback at an actual road, but use only a 0.35 m seam at an omitted
  internal axis. All expanded candidates still pass the authoritative road and
  rail intersection checks before drawing. The deterministic landscape probe
  records 48 accepted hidden-axis extensions. Eight station properties receive
  irregular muted rear planting, and 27 CBD/subcenter property surfaces receive
  deterministic rear rain-garden bands; restricting the latter to 48% avoids a
  repeated stripe pattern. This is render-layer subdivision only: topology,
  parcels, building selection and road counts remain unchanged.
  The v205 pass fixes the apparent track termination at level crossings. The
  detailed RailNetwork render bounds now cover the camera's actual asymmetric
  perspective ground footprint plus a quantized guard band instead of a fixed
  camera-centred square, so a rail edge cannot be clipped halfway through the
  visible far field. The road/rail interface also repeats only the four steel
  rail heads above each legal crossing deck after roads draw; ballast and
  sleepers remain correctly hidden beneath the crossing surface. The product
  gate records 16 embedded rail-head surfaces across four legal crossings.
  Topology, route continuity and simulation state are unchanged.
  The v206 pass turns the deterministic capture cameras into intentional product
  views. A later global 0.64 pitch assignment had silently overwritten every
  per-view pitch except Hero; capture mode now preserves the authored pitch for
  each view. Hero frames 22% of the city width at pitch 0.72, while Station,
  Residential, Industrial, Rail and Night use pitches selected for their subject.
  The central station receives one continuous blue entrance/sign frame, a roof
  identity strip and a matching entrance canopy so it survives store-image
  downsampling as a civic destination. Industrial yards are divided into broad
  truck circulation, hardstand and rough-storage surfaces before sparse props are
  added. Large industrial vacant parcels become fenced interim logistics sites;
  residential/suburban vacancies become allotments; other large central vacancies
  become fenced renewal sites with a prepared pad and road-facing construction
  access. All of this stays inside existing collision-cleared parcel footprints;
  city topology, population, buildings and road counts are unchanged.
  The gameplay placement path now uses that same parcel geometry instead of a
  fixture-only imitation. `ParcelBuildingSystem` exposes one authoritative
  oriented-footprint/corridor occupancy contract backed only by real live
  `BuildingEntity` parcels. Road preview and commit, single/double rail preview
  and atomic commit, and standard station placement reject a horizontal
  footprint that enters occupied ground with `BuildingOccupied`. Road commits
  re-form vacant zoning around their new corridor; rail, station and depot
  reservations are also part of later zoned-parcel formation, so an empty lot
  crossed by new rail cannot grow a building on top of it later. Demolition
  releases an otherwise unreserved parcel. The 50K generator's road, rail and
  building checks call the same SAT/segment primitives. Core tests cover empty,
  occupied and demolished lifecycle states plus rail-aware parcel exclusion.
  Height-aware 3D exceptions
  for tunnels/viaducts are not yet modelled, so the placement gate intentionally
  rejects such horizontal overlaps conservatively rather than allowing a visual
  penetration.
  The v208 pass improves product composition without changing the city spatial
  contract. Hero now frames 20% of the fixture at pitch 0.82 and target height
  6 m, while Station frames 28% at pitch 0.79 and Industrial frames 28% at
  pitch 0.78. In `RoadCamera`, increasing pitch moves toward the horizon; these
  values therefore give the station hall, train and surrounding façades more
  vertical presence than the v207 model-like aerial crop. Industrial Yard and
  VacantLot surfaces now share a gate-aligned entry spine, rear turning head and
  two side work cells, all remaining inside the existing parcel footprint. The
  visually dominant centre-district renewal lot was not an industrial parcel;
  its giant finished-grey pad is now a gravel working court with a smaller slab
  and visible strip footings, so it reads as construction in the Industrial
  product view. Compared with v207, Hero, Station and Industrial change 92.645%,
  99.097% and 97.561% of pixels respectively; unchanged-camera views differ only
  where the revised site surfaces are visible (Residential remains byte-identical).
  Earlier shadow-only, whole-cell-suppression, and rectangular-parcel-expansion
  experiments were reverted. The
  2026-08-30 quick gate passed 22/22 tests at population 50,352, 1,089 buildings,
  656 roads, and 64.533 FPS.
  The v209 pass improves building-scale readability without changing parcel,
  road or rail placement. Medium/high-density residential, commercial and
  office buildings receive one broad podium cornice, and eligible flat roofs
  receive a thin four-sided coping around the highest structural mass rather
  than around rooftop equipment. These deliberately broad geometry cues remain
  visible after store-image downsampling; all seven views change by 1.826% to
  4.007% versus v208. Ragged inactive cells immediately adjoining the playable
  city receive three small, low-contrast meadow disks and two or three sparse
  trees; rail-touched cells remain excluded. This is render-only dressing and
  does not authorize zoning or create simulation collision. A deterministic
  `edge` capture preset now exposes the actual fixture boundary for continued
  QA; it also shows that terrain beyond the transition remains too uniform and
  is not yet a finished product backdrop. The 2026-08-30 quick gate passed
  22/22 tests at population 50,408, 1,089 buildings, 656 roads, and 58.403 FPS.
  The v210 pass separates traffic diagnostics from the normal road material.
  `RoadRenderPageCache` continues caching the authoritative per-segment V/C
  class, but packs it into GPU road colours only in transport modes 4--6
  (traffic volume, congestion and V/C). Normal play and deterministic product
  captures use neutral asphalt; selected roads retain their cyan highlight.
  The cache switch survives LOD prewarming and tests cover hide, selection and
  re-enable transitions. The seven cropped product views remain byte-identical
  to v209 because their visible roads were not congested, while the boundary QA
  view changes 7.398% and removes every unintended crimson road surface. The
  2026-08-30 quick gate passed 22/22 tests at population 50,408, 1,089 buildings,
  656 roads, and 54.814 FPS.
  The v211 pass replaces the unfinished uniform outer board with a deterministic
  peri-urban transition while preserving the playable-city simulation contract.
  The authored double-track route now has real RailNetwork nodes and edges beyond
  both city limits instead of ending at the fixture boundary. Product landscape
  mode adds a matching external brown ballast bed, sleepers and rail heads above
  the field layer so the railway remains continuous and legible as it leaves the
  city; topology, trains and catenary remain RailNetwork-owned. Thirty large
  meadow, fallow and worked-earth parcels form an intentionally sparse outer
  agricultural band, supported by ten broken/gated hedgerow spans, fourteen farm
  access tracks and fifty trees or small copses. Every accepted hedge, track and
  tree candidate is checked against the authoritative road surfaces, extended
  rail corridor and all buildable footprints. Two rail-proximate candidates are
  rejected and the deterministic gate records zero accepted road, rail or
  building clearance violations. Four fixed `edge_south`, `edge_north`,
  `edge_west` and `edge_east` capture presets expose all borders and both rail
  exits for repeatable QA. The final seven-view product suite shows no central
  city regression; the boundary is primarily visible in the dedicated edge
  views. The 2026-08-30 mandatory `web-ui-release` build and quick gate passed
  22/22 tests at population 50,408, 1,089 buildings, 217 open-space parcels,
  34,000 jobs, 656 roads, and 58.311 FPS.
  The v212 pass addresses the most visible remaining façade failure without
  changing placement, footprints or simulation state. The source `window*_dark`
  photographs are near-black night interiors; using them on narrow repeated
  window geometry made daytime towers read as walls punctured by black slots.
  All 24 medium/high residential, commercial and office assets now use a seventh,
  texture-free daytime-glazing material for their repeated bays, with restrained
  residential, commercial and office tint families. Fifteen assets retain one of
  three side-window grammars. The other nine keep credible party/service walls
  but receive four shallow same-material pilasters, producing only a geometric
  shadow break instead of a conspicuous contrasting stripe. Ground-floor
  frontages retain photographed interiors and the night view retains its existing
  lit entrance rhythm. The built-in asset contract tests the seven materials,
  all 24 facade bays, the 15/9 side-treatment split, object-count caps and preview
  mesh generation. Versus v211, the seven fixed views change only 0.662% to
  1.973% of pixels; Hero and Station receive the largest changes and no view shows
  a spatial regression. The 2026-08-30 mandatory `web-ui-release` build and quick
  gate passed 22/22 tests at population 50,408, 1,089 buildings, 217 open-space
  parcels, 34,000 jobs, 656 roads, and 57.653 FPS.
  The v213 pass subdivides additional large paved properties without changing
  their authoritative occupancy. Twenty-three industrial buildings with a real
  side clearance of at least 2.8 m receive one broad work cell, placed wholly
  inside the already road/rail/station-fitted lot pad and outside the building
  footprint. Its concrete/asphalt family is always the opposite of the parent
  pad, avoiding valid but invisible same-material overlays. Four large CBD or
  subcentre commercial, mixed-use or office properties that did not receive a
  bioswale receive one rear loading/service court inside the accepted property
  surface. The deterministic landscape gate requires both counts to be positive,
  bounded by their source-property counts and identical across rebuilds. Versus
  v212, Industrial changes 0.198% of pixels, Overview 0.137%, Rail 0.121%,
  Station 0.111% and Night 0.082%; Residential and Hero remain byte-identical.
  The 2026-08-30 mandatory `web-ui-release` build and quick gate passed 22/22
  tests at population 50,408, 1,089 buildings, 217 open-space parcels, 34,000
  jobs, 656 roads, and a one-run probe result of 51.39 FPS.
  The v214 pass fixes the remaining low-rise building-depth failure without
  changing any growable footprint, parcel or city placement. All six low-density
  residential assets retain their gable, hip or mono-pitch roof family but add
  one same-material ridge/high-edge cap and one array-backed pair of eave fascias,
  so the roof planes retain thickness after store-image downsampling. The three
  low commercial and three low office assets no longer stretch their window
  photography over the complete main body: each uses a non-emissive wall mass,
  retains a bounded photographed entrance/shopfront, and adds restrained
  texture-free glazing bays, a shallow four-sided roof coping and one rooftop
  service unit. Night captures therefore keep lit entrances without turning the
  whole low-rise building into a lamp. The built-in catalog contract covers all
  6/3/3 treatments, wall/glazing material roles, array bounds, preview mesh
  generation and the existing ten-object-per-asset cap. Versus v213, Residential
  changes 13.275% of pixels, Overview 9.440%, Rail 7.187%, Night 4.542%,
  Industrial 3.688%, Station 2.486% and Hero 2.424%. The 2026-08-30 mandatory
  `web-ui-release` build and quick gate passed 22/22 tests at population 50,408,
  1,089 buildings, 217 open-space parcels, 34,000 jobs, 656 roads, and 64.989 FPS.
  The v215 pass changes only deterministic store-capture composition. Station
  now frames 17% of the fixture width, looks nearly across the rail axis at yaw
  -0.08 and uses pitch 0.86, making the concourse, platforms and stopped train
  the explicit subject. Hero retains the useful diagonal station/CBD axis but
  backs out to 22% width, so it sells the surrounding district rather than
  duplicating Station. Night moves from a 46% district survey to a 31% lit
  station-and-approach composition. Candidate industrial close-ups and alternate
  day/twilight hours were rejected because they increased anonymous grey area or
  did not materially change the lighting; Industrial and all scripted capture
  times remain at their v214 values. Versus v214, Station, Hero and Night change
  99.305%, 93.044% and 98.863% of pixels respectively, while Overview,
  Residential, Industrial and Rail are byte-identical. No topology, simulation,
  parcel, building, road, rail, landscape or material state changed. The
  2026-08-31 mandatory `web-ui-release` build and quick gate passed 22/22 tests
  at population 50,408, 1,089 buildings, 217 open-space parcels, 34,000 jobs,
  656 roads, and 63.503 FPS.
  The v216 pass gives rail stations explicit component-owned night lighting
  without making their complete mesh emissive. Three station surface contracts
  distinguish warm platform/canopy fixtures, occupied cool glazing and blue
  civic signage; concrete, roofs and supports remain under the existing
  moonlight model. Both the generic and central-station mesh tests require all
  three component families. An initial broad, over-bright canopy treatment was
  rejected and replaced by the restrained version in the formal seven-view
  set. Against v215, Station changes 0.368% of pixels, Night 0.091%, Hero
  0.092%, Rail 0.026% and Overview 0.010%; Residential and Industrial are
  byte-identical. The lighting audit confirmed that residential, commercial
  and office growables already carry deterministic use/time-based emissive
  window schedules, while street lamps, signals and road vehicles already have
  night emission. Industrial growables intentionally keep their frontage
  emission at zero, and rail vehicles still lack explicit interior/head/tail
  lights; those are separate future art passes. The 2026-08-31 mandatory
  `web-ui-release` build and quick gate passed 22/22 tests at population 50,408,
  1,089 buildings, 217 open-space parcels, 34,000 jobs, 656 roads, and 59.468
  FPS.
  The v217 pass replaces station-scale luminous strips with four small recessed
  fixtures per platform and three entrance fixtures. Broad horizontal bridge
  glazing and the rooftop skylight no longer emit; the occupied hall is instead
  divided into restrained, two-sided warm window bays that remain dark glazing
  in daylight. Existing platform and plaza vertices carry local light-pool
  coordinates, so the night shader can illuminate the owned walking surfaces
  without adding a daytime slab or grey ground patch. Commuter trains now have
  warm four-pane window rhythms plus white leading and red trailing lamps. The
  mesh contract tests require station platform/plaza light-pool markers and all
  three train-light families, and verify the fixture route's leading lights are
  ahead of its tail lights. A first over-dark station/white train-window
  candidate, a second pure-white station-bay candidate, and a geometry-heavy
  four-quad-per-car window implementation were rejected; the final train uses
  one shader-clipped side band per car. Against v216, Station changes 0.595% of
  pixels, Hero 0.225%, Night 0.170%, Rail 0.069%, Industrial 0.031% and Overview
  0.029%; Residential is byte-identical. The 2026-08-31 mandatory
  `web-ui-release` quick gate passed 22/22 tests at population 50,408, 1,089
  buildings, 217 open-space parcels, 34,000 jobs and 656 roads. Its initial FPS
  sample was 56.806; two immediate identical-state repeats measured 63.684 and
  64.615 FPS, and the final recorded probe measured 59.723 FPS.
  The v218 pass makes the seven built-in industrial growables identifiable as
  factories at both gallery and 50K store-camera scales. Every production hall
  now has one array-backed row of two to four full-height roller doors below its
  loading canopy, using a dark non-emissive metal accent. The three existing
  sawtooth, long-span and clerestory roof families now use distinct muted
  blue-grey, green-grey and aged-zinc palettes instead of converging on pale
  concrete. Catalog tests require all seven loading-door rows, bounded array
  counts, all three roof/material families, zero door emission and the existing
  ten-object asset cap. The two affected noon gallery pages change 33.891% and
  26.154% of pixels; against v217 the formal Industrial image changes 3.893%,
  Overview 0.064% and Rail 0.001%, while Hero, Station, Residential and Night
  are byte-identical. Authored city geometry grows by only 1,584 vertices and
  792 triangles. The 2026-08-31 mandatory `web-ui-release` quick gate passed
  22/22 tests at population 50,408, 1,089 buildings, 217 open-space parcels,
  34,000 jobs and 656 roads. Three short FPS samples measured 56.349, 57.305
  and 62.397 FPS; the variance overlaps the v217 probe range.
  The v219 pass replaces anonymous district substrate in 17 clean industrial
  road cells with building-owned property surfaces planned from the actual
  growable footprints. Cells containing rail reserve, station/public-realm
  occupancy, authored open space, or any non-building occupant remain excluded;
  every candidate retains the existing road, rail and component-reuse rejection
  paths, while mixed-occupant cells remain excluded. Eleven properties receive a continuous
  road-facing access and all 17 receive one broad rear loading/work band opposite
  the real building frontage. The result divides each site into frontage,
  building and rear work land without adding routable roads or small prop scatter.
  Against v218, only the formal Industrial frame changes (39,595 pixels, 1.909%);
  Overview, Station, Residential, Rail, Hero and Night are byte-identical.
  Landscape cost rises by 180 vertices and 90 triangles. The 2026-08-31 mandatory
  `web-ui-release` quick gate passed 22/22 tests at population 50,352, 1,089
  buildings, 217 open-space parcels, 34,000 jobs and 656 roads at 63.942 FPS.
  The v220 pass removes the remaining one-material central property slabs at
  the store-camera scale. Every accepted non-industrial property surface at
  least 7 m by 7 m now receives a frontage/rear use division derived from its
  real building frontage: all 48 large surfaces are covered, comprising eight
  station public-realm properties, 28 muted planted rear courts and 12 business
  loading/service courts. The overlays remain inside the already accepted
  property footprint and add no routable street, parcel, collision object or
  prop scatter. An initial low-elevation version was rejected because it
  z-fought with later lot ground; the adopted surfaces sit above that ground
  layer and are clean in all seven formal views. Against v219, changed pixels
  are Overview 0.629%, Station 0.011%, Residential 0.015%, Industrial 0.726%,
  Rail 0.662%, Hero 0.077% and Night 0.290%. Landscape cost rises by 132
  vertices and 66 triangles to 42,055 vertices and 46,862 triangles. The
  2026-08-31 mandatory `web-ui-release` quick gate passed 22/22 tests at
  population 50,408, 1,089 buildings, 217 open-space parcels, 34,000 jobs and
  656 roads at 62.428 FPS.
  The v233 pass closes the remaining broad, one-material central residuals.
  Property planning now works in mixed-occupancy cells by clipping each proposed
  surface around the actual non-building occupants and earlier authored reuse,
  and it can derive a road-aligned property from the real building frontage when
  an axis-aligned subdivision cannot represent the site. Nonrectangular central
  components also receive up to two compact SAT-validated microcourts per
  component: worn-asphalt parking courts or planted rain-garden courts, never a
  generic beige slab. All 12 accepted courts have an internal use division and
  remain clear of gameplay parcels, road surfaces and rail reserve. The formal
  v233 Hero target crop changes 14.723% of pixels above an 8-level threshold
  relative to v220 (MAE 7.976); whole-frame changes remain bounded between
  0.871% and 5.531% across the seven views. The adopted seven-view set is clean
  in Hero, Overview, Station, Residential, Industrial, Rail and Night. The
  2026-08-31 mandatory `web-ui-release` quick gate passed 22/22 tests at
  population 50,408, 1,089 buildings, 217 open-space parcels, 34,000 jobs and
  656 roads at 59.135 FPS.
  The v238 pass replaces the former short box-marker trains with one shared,
  bounded Tokyo-area commuter-EMU builder. Capture services use a three-car
  formation of 19.35 m bodies with 0.42 m gangway gaps; each car has four door
  bays per side, explicit passenger glazing, two bogies, wheel silhouettes,
  underfloor equipment and two roof HVAC units. Formation ends add dark cab
  glazing, destination panels and directional white/red lamps, while motor
  cars add a spatial diamond pantograph and collector bar. The same builder is
  used by generated TrainDocument visuals, including the ten-car preset, and
  rejects commuter rendering below 12 m rather than crushing the fixed door
  layout. The Station camera now contains the complete three-car subject. In
  the formal comparison against v233, Residential and Industrial remain
  byte-identical; changes are confined to trains in Overview, Rail, Hero and
  Night plus the intentional Station reframing. The adopted seven-view set is
  clean at both city and railway-product scales. The 2026-08-31 mandatory
  `web-ui-release` quick gate passed 22/22 tests at population 50,408, 1,089
  buildings, 217 open-space parcels, 34,000 jobs and 656 roads at 59.526 FPS.
  The v239 pass replaces high-quality FXAA-only presentation with an eight-step
  sub-pixel temporal sequence. Current depth is reconstructed through the
  inverse jittered camera transform, reprojected into the previous camera, and
  resolved against one of two ping-pong HDR histories. A cross-neighbourhood
  color clamp, luminance-reactive weight, depth-edge rejection and camera-
  discontinuity reset bound ghosting; lower presets retain the stable spatial
  resolve.
  Night bloom now extracts HDR-authored panes and lamps at half resolution and
  builds a second quarter-resolution falloff instead of sampling four distant
  full-resolution pixels. SSAO adds a four-tap sub-two-pixel contact term, and
  the final ACES pass applies restrained daylight/night split-tone grading.
  Two independent Station processes produce the same SHA-256. Relative to
  v238, formal frames change 4.765-9.890% of pixels above an eight-level
  threshold with low 2.198-3.221 RGB mean absolute error; all seven pass visual
  review without rail/fence loss, black contact outlines, ghosting or bloom
  washout. The 2026-08-31 mandatory `web-ui-release` quick gate passed 22/22
  tests at population 50,408, 1,089 buildings, 217 open-space parcels, 34,000
  jobs and 656 roads at 59.057 FPS, 0.8% below v238.
  The v240 pass adds depth-based aerial perspective in the final HDR composite.
  It removes the camera-to-target baseline before fog evaluation, so the effect
  begins behind the focal district instead of tinting the whole isometric view.
  Daylight recedes toward a restrained blue-grey atmosphere while night uses a
  weaker cool tone; the terrain-material debug modes explicitly disable it.
  Relative to v239, pixels changing by more than two levels are 17.605% in
  Overview, 13.430% in Rail and 8.340-10.252% in the district views, but only
  1.824% in Station, 2.939% in Hero and 0.813% in Night. Visual review of all
  seven frames finds no foreground washout, lost railway detail or night-light
  contamination. The 2026-08-31 mandatory `web-ui-release` quick gate passed
  22/22 tests at population 50,352, 1,089 buildings, 217 open-space parcels,
  34,000 jobs and 656 roads at 62.651 FPS.
  The v241 pass gives parcel-ground patches normalized UVs and deterministic
  asphalt, concrete, earth, soil and gravel families whose macro variation
  remains readable in wide views. Hardscape and organic patch edges weather in
  opposite directions without changing collision footprints. Building colors
  now correlate within 64 m districts and by R/C/I/O use, with restrained
  per-building deviation; residential doors and business entrance glass,
  canopies and pads give common growables a readable ground floor. Parked-car
  and pedestrian dressing is weighted by real capacity/occupancy, and the
  legacy building-light path selects stable room-sized cells with use- and
  time-dependent warm/cool light rather than emitting a whole facade. Relative
  to v240, the six unchanged-camera views change 16.984-23.760% of pixels by
  more than two levels but only 0.306-4.274% by more than eight levels. Hero is
  intentionally reframed (90.392% over two levels) so the station and arriving
  train survive thumbnail reduction; two independent Hero captures have the
  same SHA-256. Visual review passes all seven frames without new overlap,
  garish zone coloring or night bloom contamination. The 2026-08-31 mandatory
  `web-ui-release` quick gate passed 22/22 tests at population 50,408, 1,089
  buildings, 217 open-space parcels, 34,000 jobs and 656 roads at 58.492 FPS.

  The 2026-09-01 rail-driving pass adds deterministic 180 m fixed blocks,
  full-formation spacing with a 25 m minimum clearance, red-signal holds and
  protected terminal reversals. Routes that cannot fit their assigned
  trainsets are rejected before overlapping consists are spawned. Scheduled
  stops clamp to the selected physical platform point within the 0.05 m
  contract. The cab now has a two-pane windshield, centre post, wipers and a
  compact desk showing live speed, ATS-P clear/stop state and movement
  authority; unrelated city HUD is suppressed until `V` restores the saved
  city camera. `--play-city=50000 --flat-terrain --play-city-cab-demo` is the
  reproducible real-WebView QA entry and does not alter ordinary playable-city
  startup. A 20,000-step runtime test covers signal holds and terminal
  reversals without breaching its configured separation. The final mandatory
  quick gate passed all 22 tests and the deterministic 50K state probe.

  A follow-up real-UI cab audit found two route-presentation defects. Legacy
  playable-city services stored their public railway as the centreline of a
  rendered double-track corridor, and the runtime briefly followed invisible
  station-centre migration links; the latter turned the ten-car cab tangent
  sideways and displaced the eye by almost a full formation. Runtime poses now
  select a visible directional track, hold on the physical platform stop while
  crossing a migration-only link, and retain the nearest public-edge heading.
  The cab camera also no longer extrapolates roughly 194 m along one straight
  segment tangent, which left shallow curves even when the train reference was
  valid. Regression tests pin both corridor lanes and forbid the track-zero
  train from acquiring the legacy link's sideways heading. A 33-second
  `--play-city-cab-demo` WebView run covered departure, intermediate dwell,
  restart and terminal reversal without leaving the selected running rails.

  The 2026-09-01 front-view alpha pass replaces that short reversing QA shuttle
  with a single regional through service. The 50K fixture retains its original
  urban railway and stations, then continues east to 24 public nodes, 23 public
  edges and an off-map fourth station roughly 20 km from the western origin.
  The ten-minute acceptance train therefore never reaches a terminus, changes
  direction or requires a turnout. Runtime poses use the same +/-1.55 m
  physical-track offsets rendered by the double-track mesh; a 12,000-tick test
  checks every pose against that visible rail within 0.06 m and rejects invalid
  state, transition limiting or heading changes above 90 degrees.

  The front window no longer has a central mullion, the instrument desk is
  shifted left, and the authoritative eye is 0.42 m left of track centre.
  Speed limit, next station/name/distance and stop error join live speed,
  ATS-P state and movement authority in the cab HUD, all sourced from the same
  route plan and vehicle pose. The station canopy underside was raised above
  the 2.75 m driver eye and fixture buildings now retain a larger railway
  setback, removing the initial near-camera slab and preserving catenary space.
  The post-fix 1920x1080 cab capture is
  `out/cab_alpha/cab_alpha_after.bmp`.

  Rail save section v5 now serializes the runtime service bindings and vehicle
  state, including route index, edge distance, velocity, travel direction,
  dwell, fixed ticks and movement authority. Load validates the saved state
  against the restored RailNetwork, rebuilds route plans from that graph and
  recomputes block occupancy before restoring poses. Runtime and whole-world
  round-trip tests verify exact continued advancement after restore; older Rail
  sections remain readable.

  The release executable now supports duration-based acceptance capture with
  explicit client resolution. The adopted artifact is
  `out/cab_alpha/cab_soak_600s_1080.txt`: 600.001 wall seconds, 12,000 fixed
  ticks / 600.000 simulation seconds (ratio 0.999999), 1920x1080, 649,546
  measured frames, 1243.54 average FPS and 171.913 1% low on this machine.
  Across 12,045 authoritative pose updates it records zero lost poses, zero
  nonphysical teleports and zero instant reversals; the maximum fixed-tick move
  is 1.52778 m and maximum heading step is 1.33644 degrees. Fixture collision
  output also reports zero building/road, building/rail, building/building,
  unauthorised-crossing and road/rail-buffer violations. The final mandatory
  `web-ui-release` quick gate passes all 22 CTests, Web UI verification and the
  deterministic 50K state probe. The front-view alpha acceptance scope is
  complete; stop further cab art work and return to the city game, prioritising
  dated graphs and comparison tools.

  The follow-up dated-graph pass completes that priority. The statistics window
  retains its exact monthly `YYYY/MM` samples and 12/36/60/120-month or full
  history ranges, while the existing labor, housing, vacancy, demand, finance,
  zoning and jobs views expose compatible multi-series overlays. Axes use
  signed automatic nice ranges with a visible range label. Hover shows every
  selected series at the exact month; clicking the chart pins that month as a
  comparison baseline and adds absolute plus relative deltas to later hover
  values. The baseline remains stable across period and series changes, marks
  itself out of range when necessary, and clears from its labeled button. The
  staged Web UI verifier now contracts these controls. A real in-app-browser
  pass verified pin, range change, third-series addition, hover deltas and clear
  with no JavaScript errors. The mandatory `web-ui-release` quick gate again
  passed all 22 CTests, Web UI verification and the deterministic 50K probe.

  The completion pass connects the remaining authoritative city-wide series:
  child / working-age / senior population, gross city product, and residential /
  commercial / industrial / office / all-use land-value indices. The statistics
  scope now says `全市`; the simulation currently has one municipality, so an
  inert district selector is no longer presented. Empty or legacy-unavailable
  series show an explicit no-data state instead of a fabricated zero line, while
  latest-value cards report previous-month or pinned-baseline deltas. Chronology
  section v2 appends these metrics without renumbering the v1 set and loads v1
  saves with the new tails marked unavailable until sampled. Unit, world-save,
  staged Web UI and deterministic probes pass, and a second in-app-browser pass
  verified the staged whole-city UI and reported no JavaScript errors.

  The city-management alpha is now complete. Residential, commercial,
  industrial and office tax controls publish authoritative targets; fire,
  police, healthcare and education budget sliders now publish authoritative
  service-funding targets. Actual revenue, service expense and civic capacity
  use separately persisted effective values, which move 50% toward each target
  once per 2,400-tick city month. The statistics window adds target/effective
  overlays for all eight policy categories, dated policy-change annotations,
  exact hover values and the existing pinned before/after comparison. Advisor
  output now identifies use-specific high tax burden, service underfunding,
  congestion-related unemployment and an in-progress policy transition instead
  of reporting only symptoms. Municipal Finance section v3 and Chronology
  section v3 persist the lagged state and appended policy history without
  renumbering v1/v2 history metrics; legacy saves initialize effective policy
  from their saved targets. Unit and world-save tests cover delayed tax revenue,
  delayed service capacity, advisor causes, restore/hash stability and legacy
  defaults. The mandatory `web-ui-release` quick gate passes all 22 CTests, the
  staged Web UI verifier and the deterministic playable 50K probe (population
  50,353, 1,085 buildings, 34,000 jobs, 656 roads, 174.831 measured FPS). A
  final in-app-browser pass verified the staged policy graph selectors and all
  four service-budget controls.

  The city-management beta closes the policy-to-outcome loop. Municipal tax
  feedback now publishes separate residential, commercial, industrial and
  office burdens into Aggregate Economy instead of leaving firm profitability
  on a generic tax input. Effective service budgets, not targets, drive civic
  capacity. Fire and police delivery accumulate into a persistent
  public-safety outcome beside health and human capital; all three feed
  productivity, housing, migration, parcel development and a new civic term in
  land value. Statistics adds five Policy Outcomes series with the existing
  dated policy markers and pinned comparison. Advisor causes retain exact
  target/effective percentages, outcome percentages, and ticks to the next
  phase step in both UI languages. Chronology v4, Economy v3, Land Value v3 and
  Outcomes v2 persist the added state with negative unavailable history tails
  and legacy defaults. A deterministic 60-month regression compares baseline,
  high-tax, service-cut and service-investment cities and checks output,
  expenditure, health, human capital, public safety and land-value direction.
  The mandatory `verify_head.bat quick` gate passes the full
  `web-ui-release` build, staged Web UI verifier, all 22 CTests and the
  deterministic playable 50K probe (population 50,354, 1,085 buildings,
  219 open spaces, 34,000 jobs, 656 roads, 166.418 measured FPS).

## Current high-value unfinished work

Use the P0 table in `metroplex_tasks.md` for details. The major open acceptance
items at handoff are:

1. Keep the completed whole-city statistics truthful. Add a district selector
   only after the simulation owns multiple authoritative municipalities and
   district histories; optional annotations or alert thresholds can then build
   on the existing dated comparison layer.
2. Add timetable/headway and passenger-loading effects on top of the completed
   fixed-block movement authority; the present scope guarantees safety and
   stopping accuracy but does not optimize a service timetable.
3. Run the current HEAD strict three-run performance gate and a 60-minute soak.
4. Improve synchronized-construction 1% low to a stable 60 FPS target.
5. Add at least one real gameplay/WebView UI image before final store submission.
   The current seven-view art set is accepted as the deterministic no-UI image
   baseline: v211 gives
   all four fixture borders a tested peri-urban land-use transition and lets the
   railway visibly continue beyond the city, while v212 replaces the black-slot
   urban windows with readable daytime glazing and restrained side-wall relief;
   v213 divides 23 industrial side clearances and four central business rear
   courts into legible working surfaces, while v214 gives all twelve low-rise
   non-industrial assets readable roof edges and bounded wall/window composition.
   Broad industrial and vacant parcels retain the legible
   v208 site grammar. v215 removes the Station/Hero duplicate framing, v216
   gives the station restrained component-owned night lighting, v217 adds
   directionally correct train window/head/tail lighting without a daytime
   ground artifact, v218 gives all seven industrial growables full-height
   loading doors and distinct long-span roof palettes, v219 turns 17 clean
   industrial cells into collision-constrained building properties with broad
   rear work bands, v220 divides all 48 store-camera-large central properties
   into legible frontage and rear uses, v233 clips mixed-occupancy central
   properties and composes the remaining irregular residuals as 12 bounded
   parking/rain-garden microcourts, and Night has a subject-led crop. The
   v241 adds district/use-correlated materials, readable common entrances,
   occupancy-weighted life, stable room lighting and a thumbnail-legible Hero.
   The central monotone-surface visual gate passes; industrial lighting remains
   a later optional art decision rather than a blocker for this no-UI set.
6. Define generation/save migration rules for parcel merge/split stale handles.

## Testing policy

A feature is not complete merely because its implementation exists. Use, in
order: unit/CTest logic gate, deterministic scenario and text artifact, fixed
camera capture at state boundaries, then one short real-UI E2E when input focus
or WebView composition genuinely requires it. Do not repeat the same manual GUI
test when a text or screenshot artifact can answer the question.

## Documentation caveat

`metroplex_tasks.md` contains valuable implementation history, but some dated
execution-order and Steam-screenshot language is historical. Its P0 status table,
unchecked items, recent commits, this handoff, and actual Git state take priority.
Legacy scripts that default to `build\release` or `build\web-ui` are not the
canonical product gate; invoke their underlying target from `web-ui-release` or
update them before relying on the result.
