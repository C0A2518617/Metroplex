# Station and Train Builder vertical slice

Stations are compositions of typed Platform, Track, Concourse, Entrance, Building and Connection components. Components have parent, level, elevation mode and asset revision references. `compile_station` validates IDs and requires at least one platform and track, then emits a deterministic runtime descriptor; `bind_station` uses only the public `RailNetwork::add_station` API.

Trains are ordered car formations. Each car references an Asset revision and carries length, capacity, speed, acceleration, braking, motor/trailer and destination display. `compile_train` aggregates these values and optionally checks that the referenced public `RailServiceId` exists. The existing world save format is not touched.
