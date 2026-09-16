# Full transportation economy

`transport::MultimodalTransportSystem` joins aggregate commute,
commercial/service, and freight demand with private-road and rail-transit mode
choice. Bus, tram, metro, walking, cycling, ferry, and air are reserved enum
values and extension points; they do not claim operational fidelity in this
phase.

## Demand, mode choice, and feedback

Each chunk derives commute demand from employed residents, service demand from
population and commercial activity, and freight demand from aggregate commodity
production. No person performs a per-tick path search. Road and rail generalized
costs include travel time, access, service frequency/wait, capacity, transfer
penalty, and fare. Four bounded fixed-point iterations apply:

```text
road demand -> volume/capacity -> travel time -> mode choice
```

Mode share is smoothed and capped, avoiding oscillation. Rail capacity limits
served trips and leaves explicit unmet demand. A useful rail alternative lowers
road demand; congestion raises the relative attractiveness of rail.

## Rail operations and ridership

The system consumes the existing `RailNetwork` without replacing track,
station, depot, consist, frequency, capacity, or Local/Rapid stopping-pattern
state. Effective service time counts only actual stops, so Rapid pass patterns
reduce travel time. Per-service and per-station diagnostics expose boardings,
alightings, passengers, capacity utilization, and unmet demand. Transit finance
records fare revenue, service operating cost, and maintenance cost. Visual
vehicles remain representative; absent vehicles never erase aggregate trips.

## Accessibility and persistence

Every zone publishes jobs, resident, and commercial accessibility. The land
value adapter applies these signals plus bounded congestion while preserving
other external inputs. The persistent state contains configuration, zone
aggregates, service/station ridership, smoothed mode share, cadence, finance
diagnostics, and an authoritative hash. Restore rejects non-finite, negative,
duplicate, out-of-range, and hash-corrupt state.

The phase benchmark is `metroplex_core_benchmark transport <chunks> <population>
<ticks>`. Work and memory scale with zones, aggregate freight flow, rail services,
and stations, not population.

Office jobs are published through the same job-accessibility and OD pipeline as
Commercial and Industrial jobs. They are not teleported: Office vacancies add
destination capacity, worker assignment contributes to aggregate commuting
demand, and congestion/accessibility feeds back into Office demand and growth.
