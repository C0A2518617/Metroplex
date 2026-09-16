# Interactive Tutorial

Current for Metroplex 0.1.0 on 2026-09-08. This document describes the shipped
title-screen Tutorial library and the authoritative completion rules in the
mandatory `web-ui-release` build.

Normal New City starts without a tutorial. The title screen has a Tutorial library that creates a dedicated new city for one of three selectable courses. Basic Controls ends after Camera, Road, and Zoning; City Foundations continues through Electricity, Water, Sewage, and First Residents; Your First City runs the complete 12-step sequence through Inspection, Data Views, Finance, Civic Services, and Rail. Demo may still enable the complete course; authored Sandbox fixtures leave it disabled.

The tutorial is an observer and presentation layer, not simulation authority. Construction, zoning, finance, and rail operations still use the normal `PlayerCommand` validation or the existing subsystem API. A step advances only after the authoritative operation succeeds and changes state. Previewing or cancelling a road, clicking empty terrain, submitting a rejected command, selecting the wrong zone type, or repeating an already-recorded action does not advance it. Tutorial code never creates infrastructure, changes cash, grants unlocks, or relaxes placement and rail rules.

## Controls and completion rules

| Step | Player action that completes it |
|---|---|
| Camera | Pan with WASD or right-drag **and** zoom with the mouse wheel. Q/E, R/F, and Z/X rotate the camera. Middle-drag continuously rotates an active building placement while moving it over the ground. |
| Road | Follow the Local Street guidance and successfully build a road using the normal two-click road tool. Preview and cancel do not count. |
| Zoning | Successfully apply Residential zoning beside a road. Zoning is permission; it does not immediately create development. |
| Electricity | Build a power plant and power line, then run the simulation until the authoritative network confirms that an enabled, positive-capacity plant is connected to an enabled line. |
| Water | Build a water plant and pipe, then run the simulation until the authoritative water network confirms their connection. Supply capacity remains separate from physical reach. |
| Sewage | Build a sewage treatment plant and pipe, then run the simulation until the authoritative sewage network confirms their connection. Treatment capacity remains separate from physical reach. |
| First Residents | Run the simulation until residential construction starts, a completed home provides residential capacity, and the authoritative world population reaches at least one. This final wait verifies the road, zoning, and all three utility networks together. |
| Inspection | Use the magnifying-glass Inspect control and select an existing building, parcel, road, utility, or facility. Empty terrain does not count. During this step, inspecting a utility facility does not auto-open its diagnostic overlay, so the following Data Views action remains explicit. |
| Data Views | Activate any available diagnostic overlay. |
| Finance | Open Finance, then follow the highlighted tabs through the current balance, tax rates, public-service budgets, and municipal debt. Close the window after reviewing all four sections; no financial mutation is required. |
| Civic Services | Successfully build an available civic facility. Coverage is reach; capacity is the amount of demand that can be served. |
| Rail | Follow distinct Stations, Depot, Track, and Services prompts. Place two stations and a depot first, connect their throats with track, choose **Create a new line**, select the cyan stop points on two connected stations in order, and choose **Open service**. Normal slope, curvature, connectivity, and placement rules apply. |

The three utility steps and First Residents expose three-item checklists in the Web UI. Facility/line construction updates immediately; connection, construction, completion, and population come from `ProgressMetrics` on simulation ticks. Finance exposes a five-item checklist and moves the locator through Tax Rates, Maintenance/Service Budgets, Debt, and the window close control; opening the window alone cannot advance to Civic Services. The rail step also uses substeps so partial progress is visible and survives save/load. Its locator moves from the station card to the depot, track card, Services tab, route-start action, station-selection guide, and final Open Service action. Its service action is accepted only after track, two stations, and a depot have succeeded.

Civic Services and Rail stay subject to normal progression. If Settlement has not unlocked them, the tutorial card explains that population or developed floor area advances Settlement and shows its authoritative percentage instead of leaving the player at an unexplained disabled control.

## State and presentation

`GameSession::record_action()` accepts semantic `TutorialAction` values from successful command/API adapters. Utility facilities and lines use distinct actions. `GameSession::tick()` then reconciles the current tutorial step with authoritative facility counts, line counts, network connectivity, building progression, and population, so construction completed early is recognized on later simulation ticks. `TutorialState` owns the onboarding progress: active/current step, substep, completed/skipped flags, timestamps, per-step completion, compact progress flags, and the number of rail stations recorded. `GameRules::tutorial_course` selects the course endpoint, while `tutorial_enabled` records whether this city was launched from the Tutorial library.

`TutorialSnapshot` is the read-only UI contract. It contains title, instruction, contextual hint, progress, the selected course's step count, visibility, skip availability, simulation/unlock waiting state, checklist flags, Settlement progress, and a `TutorialHighlightTarget`. The Web UI moves its highlight from the facility tab and facility card to the network tab and line card, then to simulation controls for connection verification. Hints use presentation elapsed time (first hint after 8 seconds, more specific hint after 20 seconds); this timer is never part of simulation state or `state_hash`. Tutorial, Advisor, News, and Notification remain separate models and can coexist.

When a product window is open, the Web UI measures the highlighted target and moves the tutorial card to the opposite side of the viewport. This keeps finance tabs and the close control clickable while their explanation remains visible.

The Skip Tutorial control sets `active = false`, `skipped = true`, and `completed = true` without changing the city. Natural completion briefly displays a completion message, then normal play continues unchanged.

## Persistence and determinism

Session save format 6 stores the selected course together with all tutorial progress, including partial Camera and Rail flags, plus the sustained midgame programme state. Formats 1 through 5 remain readable; older tutorial sessions migrate to the complete Your First City course and missing partial fields are initialized safely. Loading resumes at the saved step without asking for completed actions again.

Tutorial state, camera movement, hover/highlight state, hint timing, and popup duration are excluded from the simulation hash. With the same seed, accepted command sequence, and simulation ticks, enabling, displaying, skipping, or completing the tutorial does not alter simulation results.

## Known limits

- Native tutorial copy is centralized as Japanese source text and translated by the Web UI catalog. The course library, course-specific completion copy, checklists, and wait labels support Japanese and English.
- Utility connection checks prove that each supply/treatment facility joins its network. The First Residents step is the end-to-end proof that service reaches viable residential development; per-parcel capacity troubleshooting remains in Data Views and advisor guidance.
- The first tutorial teaches one basic local rail service, not Rapid, Express, Freight, timetables, or signal operations.
- The tutorial follows the product's existing unlock/UI policy and never unlocks features itself.
