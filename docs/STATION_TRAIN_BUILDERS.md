# Station and Train Builder vertical slice

Stations are compositions of typed Platform, Track, Concourse, Entrance, Building and Connection components. Components have parent, level, elevation mode and asset revision references. `compile_station` validates IDs and requires at least one platform and track, then emits a deterministic runtime descriptor; `bind_station` uses only the public `RailNetwork::add_station` API.

Trains are ordered car formations. Each car references an Asset revision and carries length, capacity, speed, acceleration, braking, motor/trailer and destination display. `compile_train` aggregates these values and optionally checks that the referenced public `RailServiceId` exists. The existing world save format is not touched.

The catalog-aware compile overloads require every Platform/Concourse/Entrance/Building or train-car reference to resolve to an immutable published `(UUID, revision)` in `PublishedAssetCatalog`. Missing or unpublished revisions fail without mutating the output; older revisions remain valid while their immutable files exist. The legacy overloads remain available for editor previews and validation-only workflows; they do not imply runtime publication.

`save_station_document`/`load_station_document` and `save_train_document`/`load_train_document` use independent versioned artifacts with temporary-file replacement. They include hierarchy, connections, elevation modes, asset references, formation performance, destination displays, service and trainset fields. Malformed or oversized artifacts are rejected transactionally and are never part of World Save.
