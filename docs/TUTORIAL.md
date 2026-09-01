# Interactive Tutorial

Standard and Demo games start with a non-modal, skippable 12-step tutorial. Sandbox leaves it disabled. The sequence is Camera, Road, Zoning, Electricity, Water, Sewage, Simulation, Inspection, Data Views, Finance, Civic Services, and Rail.

The tutorial is an observer and presentation layer, not simulation authority. Construction, zoning, finance, and rail operations still use the normal `PlayerCommand` validation or the existing subsystem API. A step advances only after the authoritative operation succeeds and changes state. Previewing or cancelling a road, clicking empty terrain, submitting a rejected command, selecting the wrong zone type, or repeating an already-recorded action does not advance it. Tutorial code never creates infrastructure, changes cash, grants unlocks, or relaxes placement and rail rules.

## Controls and completion rules

| Step | Player action that completes it |
|---|---|
| Camera | Pan with WASD or middle-drag **and** zoom with the mouse wheel or Q/E. Right-drag or Z/X rotation is optional. |
| Road | Follow the Local Street guidance and successfully build a road using the normal two-click road tool. Preview and cancel do not count. |
| Zoning | Successfully apply Residential zoning beside a road. Zoning is permission; it does not immediately create development. |
| Electricity | Successfully build a power connection between two distinct points. Coverage and capacity remain separate. |
| Water | Successfully build a water connection between two distinct points. Supply capacity is still governed by the water system. |
| Sewage | Successfully build a sewage connection. Water delivery and sewage treatment remain separate systems. |
| Simulation | Use number keys 0–9 or the lower-right controls to select Stop / 1x / 2x / 10x / 20x / 30x / 40x / 50x / 75x / 100x through `SetSimulationSpeedCommand`. |
| Inspection | Use Inspect and select an existing building, parcel, road, utility, or facility. Empty terrain does not count. |
| Data Views | Activate any available diagnostic overlay. |
| Finance | Open Finance and review revenue, operating expenses, cash, reserves, and debt; no financial mutation is required. |
| Civic Services | Successfully build an available civic facility. Coverage is reach; capacity is the amount of demand that can be served. |
| Rail | Successfully build track, place two stations, build a depot, and create an active service with a valid route, assigned depot, and trainsets. Normal slope, connectivity, and placement rules apply. |

The rail step uses substeps so partial progress is visible and survives save/load. Its service action is accepted only after track, two stations, and a depot have succeeded.

## State and presentation

`GameSession::record_action()` accepts semantic `TutorialAction` values from successful command/API adapters. `TutorialState` owns the authoritative onboarding progress: active/current step, substep, completed/skipped flags, timestamps, per-step completion, compact progress flags, and the number of rail stations recorded. Actions only affect the current step, so delayed and duplicate events cannot skip later steps.

`TutorialSnapshot` is the read-only UI contract. It contains title, instruction, contextual hint, progress, visibility, skip availability, waiting state, and a `TutorialHighlightTarget`. The player UI draws a compact overlay and highlights the relevant existing control. Hints use presentation elapsed time (first hint after 8 seconds, more specific hint after 20 seconds); this timer is never part of simulation state or `state_hash`. Tutorial, Advisor, News, and Notification remain separate models and can coexist.

The Skip Tutorial control sets `active = false`, `skipped = true`, and `completed = true` without changing the city. Natural completion briefly displays a completion message, then normal play continues unchanged.

## Persistence and determinism

Session save format 3 stores all tutorial progress, including partial Camera and Rail flags. Formats 1 and 2 remain readable; missing partial fields are initialized safely. Loading resumes at the saved step without asking for completed actions again.

Tutorial state, camera movement, hover/highlight state, hint timing, and popup duration are excluded from the simulation hash. With the same seed, accepted command sequence, and simulation ticks, enabling, displaying, skipping, or completing the tutorial does not alter simulation results.

## Known limits

- Tutorial copy is currently centralized English text rendered by the existing compact ASCII UI font; it is ready to be replaced by localization keys later.
- Utility steps use successful infrastructure construction as their completion condition. They explain coverage/capacity but do not wait indefinitely for a later utility cadence.
- The first tutorial teaches one basic local rail service, not Rapid, Express, Freight, timetables, or signal operations.
- The tutorial follows the product's existing unlock/UI policy and never unlocks features itself.
