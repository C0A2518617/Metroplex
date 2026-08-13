# Deterministic Event System

Events are data (`EventState`) rather than scripts. Each event has an id, type/category, start/end ticks, severity, bounded `EventModifier`, resolution flag and history entry. The event layer combines with base demand, policy and difficulty through `effective_modifiers()`; it never mutates building or utility state directly.

The initial deterministic catalogue covers recession, industrial boom, utility incident, major road disruption and trade opportunity. Conditions are checked every 24 ticks, active duplicates are suppressed, duration is bounded, history is retained, and at most eight events are active. Sandbox disables spawning. Event IDs derive from the session seed and monotonic sequence, making equal rules and metrics produce equal `state_hash()` values.

Events are surfaced through the notification feed. Disaster is represented by the `Disaster` category and can be extended with bounded modifiers without introducing a scripting engine.
