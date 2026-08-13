# Audio Runtime

`metroplex::audio::AudioRuntime` is a backend-neutral registry and feedback scheduler. Clips are data (`AudioClipDefinition`) with category, volume, pitch, loop, spatial flag and priority. The runtime validates WAV/OGG paths, reports missing files, and falls back silently instead of failing the game.

Categories are UI, Construction, Notification, Transport, Ambient and Music. `AudioSettings` exposes master/UI/effects/ambient/music volumes and mute. Plays create bounded emitter records that can be stopped individually or by category; an integration can map those records to XAudio2 or another platform backend without changing simulation code. Representative emitters are preferred over one source per building.

Built-in clips may be registered without a file for production-safe placeholder feedback. One-shot emitters are capped at 64 active records; when saturated, the oldest removable one-shot is recycled and looping emitters are preserved. This keeps long sessions from accumulating audio handles.

Audio is feedback only: save state and simulation determinism do not depend on loaded clips or active emitters.
