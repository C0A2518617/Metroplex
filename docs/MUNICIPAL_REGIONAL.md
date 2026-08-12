# Municipal and regional simulation foundation

`regional::RegionalSystem` separates simulation chunks from administrative
territory. A municipality owns any number of chunks, and chunk boundaries never
become political boundaries implicitly. Saves without explicit assignments can
call `ensure_default_municipality`, preserving the previous single-city model.
Stable APIs support later transfers, boundary changes, and consolidation.

## Municipality and finance model

Each municipality has a stable ID, name, tax policy, territory-derived
population/jobs, employment/unemployment, tax base, revenue, expenditure,
fiscal balance, accessibility, inbound/outbound commuters, through traffic,
imports, and exports. Utility and transit costs are allocated by service demand
without changing physical coverage. Intermunicipal agreements separately record
shared civic, utility, or transit responsibility and cost shares; political
simulation is outside v1.

## Regional flows

Workers and jobs need not share a municipality. Stable aggregate balance queues
create suburb-to-center, city-to-industrial, and other cross-border commuting.
Commodity OD is reclassified as regional freight when both ends are on-map and
as external freight when one end is an external connection. Municipality ID
zero is reserved for the outside world:

```text
on-map municipality -> on-map municipality : regional flow
on-map municipality <-> 0                   : external flow
```

Road, rail, freight, and travel demand continue across municipal borders.
No equal-growth normalization is applied, so uneven population, employment,
accessibility, and fiscal outcomes are valid states.

## Persistence and diagnostics

`RegionalPersistentState` saves definitions, chunk territory, agreements,
diagnostics, regional/external flows, cadence, and hash. The regional overview
API is the municipality diagnostics span. Restore rejects duplicate IDs,
unknown territory or agreement references, impossible flow endpoints, invalid
external flags, non-finite values, and hash mismatches.

`core_simulation_save` is the versioned, checksummed companion section format
for Utilities, Freight, Multimodal Transport, and Regional state. It validates
all four systems before atomic replacement and after load, rejects bounds,
version/endian, checksum, reference, enum, and invariant corruption, and retains
the existing world-save format unchanged for backward compatibility.

The phase benchmark is `metroplex_core_benchmark regional <chunks> <population>
<ticks> <municipalities>`. Required municipality points are 1, 4, 16, and 64.
