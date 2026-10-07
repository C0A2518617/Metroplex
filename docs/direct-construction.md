# Paid direct construction

The city toolbar now ends with **bulldozer → one empty 40 px slot → 直接建築**.
The direct tray searches and filters the running `GrowableBuildingCatalog` by
name and residential/commercial/office/industrial use. The current built-in
catalog supplies 81 eligible models; published growable assets with supported
metadata also participate. Public facilities retain their existing menus.
Prices and parcel dimensions come from native snapshots, not a second UI catalog.
The shipped built-ins have no thumbnail metadata; the review PNGs in the source
repository are LFS pointers in this environment and are not shipped UI thumbnails.
Cards therefore show the actual model name, price and lot size. No house artwork
or LFS rules were changed.

Select a card, move the model ghost onto clear ground beside a surface road,
rotate with **R**, the rotation button or right-drag, and click to build.
**Esc/right-click** cancel using the existing facility tool lifecycle. Toolbar
navigation cancels the previous tool. Successful placement clears selection:
choosing another building is explicit, and repeated world clicks cannot replay
that purchase. Native placement feedback and the tray explain invalid ground,
collisions, missing road access, insufficient funds and changed prices. When
multipliers change after selection, reselect the card to accept the new price.

## Authority and accounting

`engine/building/direct_construction.h` resolves UUID + revision against the
current catalog, derives the lot and price, checks the current quote and cash,
and stages the building system before requesting a charge. The application
uses one validation function for preview and commit, with the existing placement
solver, occupied lots/facilities, road/rail corridors and terrain checks. No
terrain modification occurs. Model load failure, invalid IDs, stale prices,
invalid footprints, failed validation or refused charges do not place a building.
Moving the staged world into authority is required to be non-throwing.

The neutral construction formula matches natural development:

- Lot dimensions in metres: `max(authored width, 10) × max(authored depth, 12)`.
  The generic minimum lot is 120 m²; the authored model remains at scale 1.
  House44 uses the finished compact property described below.
- Low/medium/high simulation storeys: 2/5/12, as in natural development.
- Floor area: `lot m² × 0.55 × storeys`.
- Base game currency: `floor area × (1 + density enum × 0.35)`.
- Existing `scaled_construction_cost` supplies difficulty, event and economy
  multipliers once. `record_construction_expense` records the paid amount in
  municipal capital expenditure and the existing construction receipt.

`available_construction_cash` respects a construction freeze. Anarchy retains
its existing facility relaxation of road/terrain/infrastructure checks; it never
waives payment. Occupied/private and purchased municipal lots remain protected
because the parcel simulation cannot represent two authoritative overlapping lots.
Undo captures **both** parcel/building and finance history, preventing a refund
that leaves the building behind. The simulation receives completed capacity and
normal occupancy/use/economic updates; no zone-growth lottery chooses the model.

## Persistence

The selected `BuildingAssetBinding` persists UUID, revision and scale; the parcel
persists orientation. Its new `player_placed` flag prevents automatic
redevelopment and road-facing rotation changes on zoning rebuild. Other
simulation updates continue normally, including occupancy, condition and tenants.
Pinned buildings cannot enter the redevelopment-candidate state. A pinned
candidate saved by the initial implementation resumes normal lifecycle updates
on its next evaluation; fire-destroyed shells retain their usual fire policy.

The building save section advances **v12 → v13** to explicitly define that flag.
Readers still accept v1–v12 and explicitly initialize the flag to false instead
of interpreting old POD padding. v8–v12 surface overrides are preserved. No other
section version or terrain authority is changed. Older executables cannot load
the new building section, as with other forward-versioned sections.

## Verification (Linux, 2026-10-07)

- UI: TypeScript and existing JavaScript syntax checks; 34 Vitest files / 189
  tests passed; Vite production build passed. Browser test script syntax passed.
- Release C++: direct construction, building placement, core simulation, save
  recovery and web message contract tests passed. Direct tests cover invalid
  ID/price/funds/freeze/footprint/rotation, no mutation on failed validation or
  payment, single charging, duplicate collision, chosen binding/orientation,
  finance restore, v12 initialization, zoning rebuild/growth and undo snapshots.
  Long-run regression adds 900 evaluations for both low and medium residential
  models under high redevelopment pressure, changing vacancy/service to verify
  ongoing occupancy, viability, condition decline and recovery. It also restores
  an existing pinned candidate and checks immediate simulation recovery.
  Tool regression covers rail station/depot → retained Inspect state → direct
  activation. Category and option reset immediately; Rotate, R and right-drag
  use the same native rotation function, invalidate the ghost and preserve the
  rotated placement footprint. Rail/utility/zoning assist categories are cleared.
- Aggregate `metroplex_tests`: aborted with missing LFS texture data and missing
  staged UI icon asset. A clean `4a58f22` worktree produced exactly the same 937
  failure/texture/error lines after normalizing checkout paths. These are baseline
  environment failures, not a passing aggregate suite.
- Chromium browser: 81 real C++ catalog entries; toolbar order/gap, opening,
  search/filter, selected ID/quote, rotate command, funds feedback, close/cancel,
  reopen, bulldozer/roads switching and 1280 px button visibility passed.
  `scripts/verify_direct_construction_ui.cjs` records native commands against
  a test-injected snapshot; it does not claim native placement execution.
- Local evidence: `out/direct-construction-ui/direct-construction.png` and
  `result.json`. The final evidence snapshot shows treasury 100,000, cost 132,
  active direct construction and a valid placement; the normal startup help
  has faded before capture. Icons were exported from the generated atlas using a temporary
  Linux helper because the existing PNG export uses Windows Imaging Component.
- Windows/DX12 full application and `web-ui-release` remain untested here.
  The native `wWinMain` integration requires that build and a live placement
  smoke test on Windows before treating this as fully verified in-game.

## Finished Two Tone Townhouse property

New direct placements of house44 (`Two Tone Townhouse（完成敷地・自転車付き）`)
use its authored compact study: **8.2 × 8.2 m** property, unchanged **4.6 × 7.4 m**
house at scale 1, local building offset **(-1.15, +0.4) m**, household seed **45**
(cycling family). Existing saved houses are not repositioned. The same catalog
revision, existing binding offsets and existing variation seed persist the choice;
there is no additional save-format change. The authored palette uses existing
variation behavior; no new palette selector is introduced.

The shared formula uses the complete 67.24 m² property: neutral price **73.964**
game currency before existing multipliers. Ghost geometry includes the shifted
house and existing lot/household planner; placement collision and road/terrain
validation use the whole property at its chosen rotation. All prior payment
validation remains shared. The generic minimum-area policy is unchanged for
natural growth and other catalog entries. This exact paid compact house has a
narrow invariant exception, including its vacant demolition remnant so saves and
undo remain valid. An occupied compact parcel requires the matching pinned
house44 binding, unit scale and exact offsets.

Normal close-view rendering now has room for the existing shed, apron, boundary
walls, bicycle and household details. Existing terrain-support/clipped-property
checks can still omit details where physically unsupported, and distance LOD
still removes household props. Vehicle access remains unvalidated/off: this preset
does **not** promise the study's parking bay, wheel stops or a functional parked
car. No asset artwork or global LOD behavior changed.

Regression coverage exercises four rotations, full-property duplicate rejection,
price, fixed-size occupancy, shed/apron/boundary and bicycle planning with ordinary
vehicle access disabled, distance LOD, compact save/load identity, invalid unpaid
binding rejection, demolition save and undo. Native Windows/DX12 visual placement
remains unverified in this Linux environment. The supplied Library screenshot
could not be materialized here; diagnosis used production geometry and the
parent reviewer's screenshot observations.
