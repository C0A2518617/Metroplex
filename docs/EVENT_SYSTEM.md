# Deterministic Event System

Events are data (`EventState`) rather than scripts. Each event has an id, type/category, start/end ticks, severity, bounded `EventModifier`, resolution flag and history entry. The event layer combines with base demand, policy and difficulty through `effective_modifiers()`; it never mutates building or utility state directly.

The active deterministic catalogue covers recession, industrial boom, utility incident, major road disruption and trade opportunity. Conditions are checked once per quarter-city-month (`ticks_per_month / 4`), not on a frame-scale prototype interval. Events last one to three city months, the same event type has a six-month post-resolution cooldown, active duplicates are suppressed, history is retained, and at most eight events are active. Sandbox disables spawning. Event IDs derive from the session seed and monotonic sequence, making equal rules and metrics produce equal `state_hash()` values.

Events are surfaced through the notification feed. Disaster is represented by the `Disaster` category and can be extended with bounded modifiers without introducing a scripting engine.
