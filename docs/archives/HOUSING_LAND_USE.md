# Housing market and residential land use

The residential system is an aggregate market. It does not create household
agents or apartment entities. Each chunk owns housing units, occupied units,
vacant units, effective capacity, price/rent indices, affordability, demand
realization, development pressure, and a construction queue.

The central distinction is:

```text
zoning permission -> potential pressure -> realized pressure
                  -> construction starts -> completion -> housing stock
```

Permission does not create a building by itself. Demand, affordability,
suitability, land value, access, civic outcomes, and available capacity must
also support the project. A permitted chunk can therefore remain vacant, while
an attractive chunk can accumulate blocked pressure when zoning disallows it.

Price and rent are separate from land value. Land value is a per-use signal
owned by `LandValueSystem`; housing price/rent are smoothed residential market
state. Household income is compared with rent to produce a bounded
affordability signal. Low affordability reduces realized demand rather than
instantly deleting households.

`HousingChunkState` maintains the invariants:

* `occupied_units <= residential_capacity`;
* `vacant_units = residential_capacity - occupied_units`;
* `housing_under_construction` is the sum of queued batches;
* construction increases capacity only at `completion_tick`;
* all market signals and pressure values are finite and bounded.

The aggregate land-use system consumes housing pressure and competes across
Residential, Commercial, Industrial, and Civic shares. Zoning permission is
kept separate from actual land-use composition, so an allowed use can still
remain undeveloped when its economic demand is absent.

The simulation order is staged: housing reads the previous tick's land value,
accessibility, civic outcome, and economy snapshots; land value then consumes
housing demand/pressure; generalized land use consumes the resulting per-use
signals. The saved market state includes the smoothing and construction phase
needed to make `1000 -> save/load -> 1000` equal to uninterrupted `2000`.

Runtime views are available with Shift+F11 and F12-F14. Plain F11 is reserved
for the global windowed/fullscreen toggle:

* Shift+F11: housing price/rent index;
* F12: vacancy;
* F13: residential development pressure;
* F14: residential density versus permitted capacity.

The housing benchmark reports vacancy, construction delay, price/rent,
affordability, demand realization, realized/blocked pressure, stability, and
continuation-safe state hashes. Full Commercial/Industrial property markets,
individual household relocation, mortgages, and building assets remain outside
this phase.
