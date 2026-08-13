# Progression and Unlocks

Milestones are evaluated in order and never regress:

| Milestone | Representative requirements |
| --- | --- |
| Settlement | 1,000 population or 500 floor-area units |
| Town | 5,000 population and municipal revenue |
| City | 20,000 population, revenue and 60% service coverage |
| Regional Center | 50,000 population, rail ridership and freight access |
| Metropolis | 100,000 population, employment and rail ridership |

Difficulty scales milestone targets. Completion records the simulation tick and grants the next tool group: collectors/arterials/industrial/civic/rail first, then highway/rapid rail/advanced utilities/civic and regional tools. Unlock checks are idempotent and are represented by `UnlockId`, so UI and save adapters do not depend on string matching.

Objectives use fixed data types (`ReachPopulation`, `MaintainBudget`, `ReachEmployment`, `ProvideServiceCoverage`, `ReachTransitRidership`, `ReduceCongestion`). Their progress is clamped to 0..1 and remains complete once reached.
