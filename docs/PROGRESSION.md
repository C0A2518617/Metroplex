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

After City, the final three objectives become visible city programmes. Each threshold must be maintained for three complete city months while cash is non-negative, fiscal stress is below 65%, and no expenditure is unfunded. Breaking any condition resets that programme's duration clock. Completion grants a permanent, visible result:

| Programme | Three-month condition | Permanent reward |
| --- | --- | --- |
| Reliable Services | At least 80% combined utility and civic coverage | 8% lower construction costs |
| Rail Habit | At least 500 rail riders per hour | 5% stronger demand |
| Moving City | Congestion at or below 70% | 8% more export capacity |

The Advisor shows threshold progress, maintained months, finance qualification, and the exact reward. Programme streaks and completion timestamps are authoritative session state and survive save/load.
