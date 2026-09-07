# Progression and Unlocks

Milestones are evaluated strictly in order and never regress. Only the first incomplete milestone may advance or complete during a simulation tick; a prebuilt or loaded metropolis therefore cannot emit all five completions at once:

| Milestone | Representative requirements |
| --- | --- |
| Settlement | 1,000 population or 500 floor-area units |
| Town | 5,000 population and municipal revenue |
| City | 20,000 population, revenue and 60% service coverage |
| Regional Center | 50,000 population, rail ridership and freight access |
| Metropolis | 100,000 population, employment and rail ridership |

Difficulty scales milestone targets. Settlement grants collectors, arterials, industrial zoning, civic services and rail. Town grants highway, rapid rail, advanced utilities/civic and regional tools. Later milestones currently record progression without duplicating either reward set. Unlock checks are idempotent and represented by `UnlockId`.

Both sides of construction enforce the same gate. The React construction trays omit locked categories (or show the rail milestone explanation), and the native construction-command boundary rejects locked controls even if stale UI state or a crafted WebView message tries to invoke them. Construction commands use stable control IDs; translated Japanese labels are presentation only.

Objectives use fixed data types (`ReachPopulation`, `MaintainBudget`, `ReachEmployment`, `ProvideServiceCoverage`, `ReachTransitRidership`, `ReduceCongestion`). Their progress is clamped to 0..1 and remains complete once reached.
