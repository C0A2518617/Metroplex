# Local weather transition CPU component

`engine/environment/weather_transition.h` provides two normalized local response
channels: visible rainfall and surface moisture. A caller supplies a rainfall
target and elapsed seconds. Defaults are 5 seconds for rainfall, 30 seconds for
wetting and 180 seconds for drying. Moisture follows the rainfall target with
its own response; it is an artistic index, not water depth or a hydrology model.

This is a standalone CPU foundation for roadmap 4.1 line 231 (continuous weather
changes) and 4.3 lines 248/252 (rain-dependent moisture and gradual drying).
**It is not connected to live weather, rendering, audio or saved city state.**
These roadmap requirements remain incomplete until integrated and validated.

For a target held constant, subdividing elapsed time changes only floating-point
rounding. Zero elapsed time pauses both channels. Invalid times/targets reject
without partial mutation; finite targets saturate to `[0,1]`. Time constants must
be positive and finite, otherwise each invalid field uses its default. Callers
own suspension/resume policy: this type does not silently cap elapsed time.

The header has no engine-library, allocation, threading, clock or GPU dependency.
Run the independent CPU regression with:

```sh
cmake --build build/web-ui-release --target metroplex_weather_transition_tests --config Release
ctest --test-dir build/web-ui-release -C Release -R '^metroplex_weather_transition_tests$' --output-on-failure
```

Use the mandatory `web-ui-release` configuration with `BUILD_TESTING=ON`; see
[development instructions](DEVELOPER_PLAYBOOK.md). Tests cover analytic response values,
constant-target timestep subdivision, pause/continuity, residual wetness after
rain, eventual drying, invalid-input atomicity and extreme intervals.

Before live integration, define target/time authority and photo overrides,
spatial storage, save policy, and canonical material/atmosphere/audio consumers.
The existing scene root signature is already at its 64-DWORD budget and the
legacy weather pack is binary; this component does not change that contract.
Continuous GPU channels require a separate reviewed renderer/shader change.
Particles, shelter, puddles, spatial weather movement and visual/performance
acceptance are outside this component.
