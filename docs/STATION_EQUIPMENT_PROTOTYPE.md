# Local station equipment prototype

Ordinary unbound surface Local stations receive photo-grounded, fixed-size equipment across all five platform-length presets. Custom/elevated stations retain their own rendering contracts. Equipment fits currently built hall/platform space; it does not reserve future land or change station IDs, service authority or Rail16 persistence.

## Static fittings

`graphics::station_static_equipment::layout` is the shared metre-space definition for geometry and pedestrian obstruction/queue checks. It supplies complete rotated footprints, vertical extents and queue-clearance requirements. Small details may disappear at a distant render LOD, but their physical access exclusions remain.

- Vertical nameplates attach to existing canopy posts, with visible bands/brackets. They use the actual station name. Japanese text stacks complete Unicode scalars; Latin names retain glyph spacing on a rotated baseline. Long text uses an explicit ellipsis. No readings, station codes or romanization are invented
- A yellow 出口/EXIT sign follows the authored shared exit route. There are no fictional east/west exits, bus/taxi services or extra gates
- One neutral framed information panel occupies an existing hall wall. `PosterContent` is a source-level artwork slot; this prototype provides no poster editor, external texture-loading interface or commercial advertisement
- A compact ticket-machine visual shell occupies the unpaid side of the hall, sharing the Central station construction helper. It adds no purchase/payment behavior
- The existing vending and recycling-companion geometry is reused at its original scale in a rear platform equipment bay. It adds no inventory, sales or vending simulation
- Existing Near-detail camera groups remain present; selected nameplate bays avoid them. Cameras are visual equipment only

The vending bay can reduce available representative queue slots where they would otherwise intersect equipment. Aggregate waiting demand/capacity remains unchanged. The pedestrian graph revision is incremented so relevant live presentations reconstruct safely.

## Live approach indicator

`RailVehicleRuntime::station_approaches` is a read-only query over physical route encounters, including intermediate stations omitted from the passenger stopping pattern. It uses actual direction, route distance, physical track and service/binding validity. An inactive or stale service does not invent a running train.

The compact suspended amber display distinguishes a stopping approach from a through train. Through warnings persist while the train tail occupies the platform area. There is no invented countdown. The blink phase comes from the authoritative simulation tick, so pause freezes it and load/reset is deterministic. Existing information-cache refresh and presentation throttles bound updates; no full static station mesh is regenerated to blink the display. The LED face uses a bounded 80×24 matrix rather than font-resolution-dependent geometry.

Static enclosure and live face share anchors. Placement avoids the existing service board, platform-number hanging guide, posts and stairwell. The housing leaves 2.28 m above deck in this stock geometry; this is an engine-clearance fact, not railway electrical or regulatory certification.

## Verification boundaries

Linux source tests, actual triangle/path checks and CPU measurements cover the supported prototype. Offline images are renders of engine-exported geometry, not DX12 screenshots. Windows/DX12, native WebView2 and GPU FPS remain unverified. Static elevators and the bounded Local pedestrian presentation retain their existing limitations.
