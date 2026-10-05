# Local-station pedestrian presentation prototype

## What is implemented

Ordinary unbound surface Local stations use an author-data route graph with directed entrance/exit gate lanes, stairs, bridge, platform paths, queue regions and furniture exclusions. `StationPedestrianRouteDefinition` exposes node/edge widths, access roles, floor positions, queue regions and opt-in ground-approach limits. The stock graph is a definition consumed by generic validation/transform/path functions; this is not a graphical route editor or arbitrary external asset importer.

Visible people are stable, ephemeral representatives of existing aggregate demand. They enter from a real roadsidewalk, traverse the public entrance/IC zone, use the near platform or stairs/bridge to the far platform, wait in a safe door queue and cross an open doorway. Alighting is shown before boarding. Door/formation coordinates use the same known generic three-car contract as the floor marks. Unknown/mixed authored formations do not invent door locations. People are not a second population, fare, ridership or capacity authority.

Initial reconstruction can represent existing aggregate waiting directly in queues. The separate new-entry journey has been tested with one stable ID from sidewalk to gate/bridge/queue and a later actual train departure cycle. Its wardrobe and identity do not change between these stages. Demand reductions use a visible exit route where available, rather than counting as boarding.

## Real access and placement

A real pedestrian sidewalk is required. Stock public ports can use up to 2m of outward, existing-surface approach measured to the sidewalk's outer edge. Center and both shoulders of the 0.8m approach are checked against actual dry ground or declared existing module paving. Excessive slope/crossfall, boundary steps over 0.22m, roads, rails and built obstacles fail closed. Junction shortcuts and arbitrary long grass paths are not supported.

The ordinary parallel-road station placement leaves a 1.7m setback. It now connects through this validated ground approach; the inspector explicitly distinguishes unpaved ground from existing paving. No invisible pavement is built and no future land is reserved. If later construction obstructs the approach, it becomes blocked instead of demolishing or moving those objects. This is not step-free access.

New placement uses the real next station ID for its parity-dependent hall and may half-turn a surface Local station to face the pedestrian road while preserving its chosen track axis. Existing stations are never automatically rotated or relocated. Custom corridor pedestrian bands are respected. Perpendicular or wrong-facing existing stations may remain unconnected; the inspector says so.

Road furniture avoidance uses height-aware, orientation-preserving bounds from the actual Near-detail road producer, including its junction cutbacks, corridor bindings and driveway furniture spacing. It chooses a clear segment of the same sidewalk; it never moves poles or diverts people into the carriageway. Prototype limits fail closed: road segments over 512m, endpoint degree over8, excessive source geometry/obstacle counts, or a candidate crossing an unsupported lowered driveway ramp can be blocked. The metadata-only cache retains at most64 entries. These are access-proof limits, not changes to road or traffic authority.

Installed shop paving can be used as an existing supported surface. The elevator set remains stationary architecture with closed upper doors. Pedestrians never teleport through it or use it as a vertical route.

## Bounded movement and rendering

Default presentation admission is the first 32 network-order stations, at most 96 representatives per station and 768 globally. This is not camera-resident citywide pedestrian simulation. Farther/unadmitted eligible Local stations do not fall back to fabricated legacy walkers. Other unsupported station layouts retain their previous decorative cues.

Narrow passage traffic uses bounded directional admission and local spatial bins. Exit/door traffic has priority; an inbound stream can defer visual exchange to a later real train visit. Overflow remains in aggregate demand. No door opening, train movement or artificial boarding is invented to clear queues.

Ten existing citizen appearances are reused. Near renders at most 96 per station/192 total; Medium 48/96; Far has no individual people. Caps use the current view, not the large static-rail residency buffer. Active alighting/boarding gets priority at the cap. Crowded walking uses shorter, distance-correct shuffle gait rather than intersecting full-stride feet. Stair and curb poses use nearby authored tread surfaces to raise each foot, with a bounded lower-leg correction; root, torso and head positions remain on the validated route. This is a presentation pose correction, not a general-purpose character physics system. Known generic train birth/retirement uses an occlusion portal behind its opaque doorway; no navigable train interior is claimed.

Motion follows the authoritative 20Hz simulation ticks. Rendering interpolates those poses; pause does not advance people. Stationary crowd geometry is cached even when trains move, although cached vertices are still copied/uploaded with the train overlay. CPU timings are separated into synchronization, fixed-tick movement, mesh generation and copying; they are not GPU FPS.

## Editing and saving

Road/terrain/module/station/service changes rebuild affected route data. Unchanged local route/service signatures retain existing IDs and poses, including after distant edits. Changed or blocked routes reconstruct presentation; aggregate demand remains untouched. Save/load explicitly resets ephemeral people and reconstructs them from authoritative state. There is no new persisted pedestrian state or save-format increment: Rail16 remains current.

## Verification limits

Tests cover direct and normal-ground sidewalk access, all platform presets, rotations/hall parity, module changes, real train exchange, complete stable-ID journeys, pause/batching, cap overflow, save/reset, geometry and CPU stress. Source-mesh demonstration frames are offline renders, not native DX12 captures. Windows main-loop compilation and real WebView2 operation remain unavailable. Exact mesh tests and their documented tolerances/results belong with the reproduction package; path support/headroom alone must not be described as certification that every animated shoe never intersects a stair riser.
