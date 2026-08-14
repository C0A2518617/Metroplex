# Metroplex Audio Event / API

## Ownership and boundary

Audio is a presentation subsystem. Simulation, UI, and accepted player actions may publish semantic `AudioEvent` values, but playback success never changes a command result, simulation state, save data, or authoritative hash. Gameplay code does not know file paths, platform audio APIs, emitters, or active voices.

```text
Simulation / UI / Player Action
        -> AudioEventQueue
        -> AudioSystem / AudioDirector
        -> IAudioBackend
        -> AudioRuntimeBackend or NullAudioBackend
```

`AudioSystem` owns queue consumption, category volume, mute behavior, priority ordering, asset resolution, and spam suppression. `AudioDirector` owns transient music selection. `IAudioBackend` owns playback mechanics only.

## Events and categories

`AudioEventType` is the stable gameplay contract: UI confirm/cancel/open/close, construction and demolition success, notification severity, milestones, rail service creation, transport presentation hooks, menu/game entry, pause, and resume. The payload carries category, priority, gain, pitch, optional world position, source tick, and an optional deduplication key.

Categories are `UI`, `Construction`, `Notification`, `Transport`, `Ambient`, and `Music`. Construction and transport events can carry an aggregate world position; Metroplex does not create per-citizen or per-vehicle audio sources.

Events are frame-consumed. Publishing an event never calls a backend directly. The queue is bounded (256 events by default); when full, higher-priority feedback may replace the oldest lowest-priority event, while equal/lower-priority overflow is dropped and counted. A failed build command publishes no construction-success event.

## Spam suppression and priority

Each event type can have an `AudioSuppressionPolicy` with a cooldown in presentation ticks and a maximum number of simultaneous instances. A nonzero deduplication key collapses duplicate semantic occurrences in one frame and participates in cooldown tracking. Expired cooldown entries are removed during frame update, so unique presentation keys do not create an unbounded cache. Events are stable-sorted by `AudioPriority` before dispatch, so critical feedback is considered before ambient or low-priority transport detail.

Notification presentation tracking compares the current active issue set with the previous set. It emits only for a new issue or a severity escalation. Milestone bits are remembered in presentation state and emitted once. These caches are neither authoritative nor serialized.

## Volume and mute

`AudioSettings` exposes Master, UI, Effects, Ambient, Music, and mute. All scalar values are clamped to `[0, 1]`. Construction, Notification, and Transport use Effects. User values are copied from the existing shipping settings, whose settings file already persists all five volumes and mute.

Mute does not prevent event generation or queue consumption; it only skips backend playback. This keeps UI/gameplay behavior identical with audio enabled and disabled.

## Music and ambient

`AudioDirector` selects `MainMenu`, `CalmCity`, `GrowingCity`, `BusyCity`, `Stress`, or `Crisis` from already-published presentation inputs: current screen/pause state, population, fiscal stress, and critical crisis state. It does not recompute finance or game rules. A minimum hold period and separate stress entry/exit thresholds prevent rapid oscillation.

`MusicTransition` carries fade-out, fade-in, and crossfade intent. The current simple backend may implement this as a direct replacement, while future backends can honor the transition without changing gameplay code.

`AmbientMix` is an aggregate four-layer API for density, industry, waterfront, and rail. It deliberately has no individual citizen or vehicle sources.

## Asset mapping and missing data

`AudioAssetCatalog` maps `AudioEventType -> AudioAssetId` and `MusicState -> AudioAssetId`. Only the backend/runtime layer resolves an asset ID to runtime clip data. A missing mapping or runtime asset produces a warning and skips playback; it cannot abort gameplay.

## Backend implementations

`AudioRuntimeBackend` adapts the existing cross-platform-facing `AudioRuntime` API. `NullAudioBackend` is a no-op implementation for tests, benchmarks, headless runs, and systems without initialized audio. Neither backend has a reference back to simulation authority.

## Save/load and determinism

World and session saves do not contain active voices, sound cursors, queue contents, cooldown timestamps, notification audio tracking, ambient layers, or music presentation state. Those are reconstructed after load. Only normal user audio settings are persisted outside the authoritative city save.

The audio subsystem consumes no simulation RNG and contributes nothing to `state_hash`. Regression coverage creates identical sessions with enabled and muted/null audio and checks that authoritative hashes remain equal.

## Testing and diagnostics

`metroplex_tests` covers queue consumption; road success/failure; civic success; one-shot milestones; new and repeated critical notifications; cooldown, deduplication, and max instances; volume values and clamping; mute; missing mapping; NullBackend; and enabled/disabled determinism.

`AudioDiagnostics` exposes the last event, events consumed in the last update, queue overflow count, active voice count, played/suppressed/missing counts, music state, and master volume. This is debug-queryable state and is not an always-on production HUD.
