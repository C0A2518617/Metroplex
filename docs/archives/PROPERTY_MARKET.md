# Commercial and Industrial property market

Commercial (C) and Industrial (I) land use share the generalized land-use
system with Residential (R) and Civic land. The simulation does not create
companies, stores, or factories yet. Instead, each chunk owns an aggregate
property market for C and I.

Each market separates:

* desired employment and property demand;
* floor-space stock, occupied space, and vacant space;
* rent and occupancy feasibility;
* potential, permitted/realized, and zoning-blocked development pressure;
* under-construction floor space and delayed completion batches.

Employment demand comes from the economy's Services or Manufacturing sector.
The market can therefore show demand without immediate development: zoning may
block the use, land competition may leave no developable headroom, or a queued
construction batch may not have completed. Realized employment is always
bounded by available floor space and affordability.

Land-use conversion remains hysteretic. A use must clear the redevelopment
hysteresis band before its share changes, and construction uses the permitted
density and current R/C/I composition as its target. This prevents one noisy
tick from converting an entire district and makes redevelopment a visible,
delayed process.

Land Value consumes the previous property-market rent and pressure as external
inputs. Commercial rent and customer access therefore need not match Industrial
rent and freight access in the same chunk. The intended diagnostic is a
commercial center with high C value and a freight corridor with high I value,
not four copies of one generic attractiveness scalar.

The authoritative continuation contract includes the market state and every
queued completion. A `1000 -> save/load -> 1000` run must match an uninterrupted
2000-tick run, including floor space, vacancy, rent, pressure, and construction
completion.
