# Station equipment and information prototype

## Player operation

Select an ordinary ground-level Local station. In **Station equipment**, click the supplied Shop or Elevator set slot, inspect the world ghost and price, then Apply. Cancel/Escape dismisses it. Installed items have a separate Remove preview; removal currently gives no refund. A station can have one of each stock item. Length extensions remain separate (3/8/10/12/15 cars), retain station/module IDs, and do not move their access anchors.

Only built components and their protected circulation footprints exclude construction. Empty slot choices and possible future platform lengths reserve no land. Normal preview and commit reject occupied land. Anarchy can accept explicit spatial overlap without demolishing the other objects, but does not waive definition/ownership/uniqueness, finance, water/ground-access or railway topology constraints. Clear pedestrian access is not guaranteed when overlap is waived.

The shop is a hollow approximately 20m shell with public-side entry and a connected apron. Retail inventory, sales and economic effects are not simulated. The unique elevator set contains two paid platform-to-bridge shafts and one street-to-unpaid-hall shaft. Cabins are stationary at the lower stops and upper safety doors stay closed. Horizontal links are modeled; vertical passenger movement, accessible passenger routing and elevator operation are not implemented. This must not be described as a completed step-free station.

## Information contract

The photo-inspired board uses a stable header and two aligned service rows per platform. ARR/DEP countdowns come from current simulated vehicle timelines, not the computer clock or an invented timetable. Unknown held signals, unavailable predictions, suspended services and missing fleet are shown explicitly. Predictions refresh on simulation seconds, capped at four geometry refreshes per presentation second at fast-forward. Content changes, backwards simulation time, load and explicit invalidation bypass that throttle.

Numbered car/door floor marks use an unambiguous supported service formation and its stop direction. Mixed or authored formations without reliable metadata suppress the marks. Platform length alone never invents a formation or door count. A long platform served by a 3-car train still marks that 3-car train. These marks do not create passenger queues: existing people remain aggregate-demand presentation samples.

Static station geometry and live information have separate caches. The game disables the old static information layer. Cached live vertices currently share the train overlay upload buffer, so changing countdowns does not rebuild station structures, but moving trains still incur overlay copying/upload. CPU generation timings are not GPU FPS.

## Authoring seam and persistence

`RailStationModuleDefinition` describes stock definition identity/revision, dimensions, entry heading, uniqueness, paid/unpaid access and local component footprints/clearances. `RailStationModuleSlot` identifies an anchor and compatible definition. `rail_station_resolve_module_layout` validates and transforms compatible author data into world parts. Definitions and instances are distinct. This prototype registers two stock templates; external module import, arbitrary stock registration, a graphical asset editor and freeform mouse-world slot authoring are not implemented. Slot selection is by clickable inspector controls, followed by a world-space ghost.

Rail save section version16 persists module instances and monotonic per-station IDs. Version15 and older supported rail sections load with no modules. Unsupported IDs/kinds/revisions and malformed counters fail validation. Keep a backup before saving with this build: older binaries cannot load the new rail section. Undo/redo protects complete saved-state signatures; it rejects later rail/simulation/zoning edits rather than overwriting them. A paused session is the reliable history workflow.

## Verification scope

Linux native regression tests exercise definitions, both fixed stock slots, duplicate uniqueness, failed transactions, rotations, all five platform lengths, Anarchy/funds/grade, old/new save migration, runtime timelines and door directions. Actual triangle probes test 1.20m horizontal routes and 2.10m headroom across 270 combinations. These are game geometry checks, not certification of real railway or accessibility standards.

Native Windows main-loop compilation, DX12 material/render behavior, GPU upload performance and real WebView2 operation remain unverified in the Linux workspace. Frontend DOM contract tests, type checks and production build are separate from real native UI integration.
