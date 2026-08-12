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

Roads are selected from Local Street, Collector, Arterial, and Highway profiles. A two-click placement queues `BuildRoadCommand`; the execution result supplies created/replaced/removed ids so the road page cache, terrain dependency index, routing debounce, traffic invalidation, and visual snapshot can be updated deterministically. Delete queues `RemoveRoadCommand` and uses the same result path.

Road failure feedback uses stable codes: `InvalidGeometry`, `InvalidLocation`, `InfrastructureConflict`, and `CapacityConstraint`. Existing road snapping targets nodes and segments, including split-at-segment placement, without forcing a hidden grid onto simulation truth.

## Zoning

Residential, Commercial, Industrial, Mixed-Use, Civic, and No-Development are painted as rectangular designations. The preview is a transient rectangle; applying or clearing the area queues `ApplyZoneCommand` or `ClearZoneCommand`. Zoning policy refresh and development behavior remain owned by `ZoningSystem` and building development, not by UI code.

## Utilities and Civic

Water, sewage, and power retain the existing two-click network interaction and coverage overlays. Civic placement provides a service type, chunk, capacity, and archetype to `PlaceCivicCommand`; coverage and capacity are reported independently by the civic simulation. A disabled or unreachable facility is still inspectable and produces diagnostics rather than being hidden by the UI.

## Destructive actions and feedback

Road/facility/zone deletion is explicit and selected-target based. The command result is shown through the notification feed and the HUD warning count. The current implementation has no modal confirmation widget yet; the `confirmation_pending` state is reserved so the final UI can add confirmation without changing the command API.

## Known limitations

The current renderer exposes the HUD through the window title because font rendering and panel layout are not yet part of the DX12 pipeline. Save/load buttons, a full mouse-clickable build panel, graphical notification cards, undo/redo, and a dedicated text overlay are follow-up UI work. The command layer and view model are designed so those additions do not mutate simulation containers directly.
