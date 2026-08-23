# Construction Tools

## Shared interaction flow

```text
input
  -> typed PlayerCommand
  -> validation and stable reason code
  -> cost / constraint check
  -> simulation API mutation
  -> result + notification
  -> visual rebuild / overlay update
```

Preview geometry remains approximate and cheap. The authoritative road editor still performs snapping, intersection handling, curve tessellation, minimum-length checks, and transactional validation when the command is executed. Preview colors identify surface, bridge, tunnel, earthwork, and intervention states; final placement never trusts preview-only geometry.

## Roads

Roads are selected from the lower-right Local Street, Collector, Arterial, and Highway controls. Straight placement uses two clicks and queues `BuildRoadCommand`. Road Grid uses three clicks (starting corner, width edge, perpendicular depth), previews the complete block network, and atomically queues `BuildRoadGridCommand`. Configurable 16–64 m spacing controls the internal block pitch; a non-multiple final span still receives its outer boundary. The persistent lower HUD changes to staged guidance and shows the aggregate cost. Right-click removes one locked grid point at a time. The execution result supplies created/replaced/removed ids so the road page cache, terrain dependency index, routing debounce, traffic invalidation, and visual snapshot can be updated deterministically. Demolition mode queues `RemoveRoadCommand` from a world click and uses the same result path.

Road failure feedback uses stable codes: `InvalidGeometry`, `InvalidLocation`, `InfrastructureConflict`, and `CapacityConstraint`. Existing road snapping targets nodes and segments, including split-at-segment placement, without forcing a hidden grid onto simulation truth.

## Zoning

Residential, Commercial, Industrial, Mixed-Use, and Clear Zone are directly selectable from the zoning panel. The preview is a transient rectangle; applying or clearing the area queues `ApplyZoneCommand` or `ClearZoneCommand`. Zoning policy refresh and development behavior remain owned by `ZoningSystem` and building development, not by UI code.

## Utilities and Civic

Water, sewage, and power retain the existing two-click network interaction and coverage overlays. Civic placement provides a service type, chunk, capacity, and archetype to `PlaceCivicCommand`; coverage and capacity are reported independently by the civic simulation. A disabled or unreachable facility is still inspectable and produces diagnostics rather than being hidden by the UI.

## Destructive actions and feedback

Road/facility/zone deletion is explicit and selected-target based. The command result is shown through the notification feed and the HUD warning count. The current implementation has no modal confirmation widget yet; the `confirmation_pending` state is reserved so the final UI can add confirmation without changing the command API.

## Known limitations

The visual preview currently reports validity from the available road request shape; authoritative terrain/intersection failure still arrives from the command result. Facility footprints, operating-cost cards, demolition confirmation, undo/redo, drag zoning, and complete inspection panels are follow-up work. The command layer and view model keep those additions separate from simulation containers.
