# Metroplex Development Handoff

This file is the operational starting point for a fresh Codex conversation.
Read it before choosing work from `metroplex_tasks.md`.

## First five minutes

1. Read `AGENTS.md` instructions supplied by the workspace/session.
2. Run `git status --short`, `git branch --show-current`, and `git log -5 --oneline`.
3. Do not delete, replace, or commit unrelated untracked user files.
4. Run `verify_head.bat quick` before changing code.
5. Read the relevant subsystem document under `docs/` before implementation.

The active development branch at handoff is `codex/asset-builder-phase1`. The
last pre-handoff feature milestone is `0d204aa` (`Add playable 50000-person
sandbox`). Always trust Git for the actual current commit.

## Non-negotiable repository rules

- Use `python3`, not `python`.
- Every Metroplex product build uses the `web-ui-release` CMake preset.
- C++ owns authoritative simulation and saved state. WebView JavaScript owns
  presentation and transient panel state; it must not invent simulation truth.
- Preserve user changes and untracked files. Stage only files belonging to the
  current task.
- Prefer `rg` / `rg --files` for repository search and `apply_patch` for edits.
- Avoid long Computer Use sessions. Use CTest, deterministic commands, text or
  JSON artifacts, and a small number of fixed-camera DX12 screenshots.

## Canonical commands

```bat
build.bat                 rem build every web-ui-release target and verify UI
build.bat test            rem build plus all CTests
build.bat run             rem build and launch normal play
build.bat run 50000       rem build and launch the playable 50K city
verify_head.bat quick     rem canonical fresh-conversation baseline
verify_head.bat visual    rem quick plus building noon/midnight captures
verify_head.bat full      rem visual plus steady/burst 50K benchmarks
```

Verification artifacts are written below `out\verification\latest`. A passing
`summary.json` records the exact branch, commit, command, fixture state, and
render performance. Existing specialized shortcuts remain available:

```bat
scripts\play_city_50000.bat
scripts\benchmark_city_50000.bat --no-pause
scripts\capture_building_visuals.bat --no-pause
scripts\capture_japan_night.bat --no-pause
```

## Current architecture and fixtures

- Product UI is WebView2, including the pause menu and Japanese/English locale.
- Save files live in `%LOCALAPPDATA%\Metroplex\saves\`.
- `--play-city=50000` is a playable mixed-use sandbox with migration, WebView,
  starter services, 1,024 properties, and 34,000 job slots.
- `--benchmark-city=50000` is a deterministic performance fixture. Do not merge
  its fixed-population semantics with the playable sandbox.
- The built-in growable catalog contains 30 R/C/I/O buildings. Asset creation
  automation is documented in `docs/ASSET_COMMANDS.md`.
- Performance captures and deterministic screenshot modes must not write to the
  player's autosave slot.

## Current high-value unfinished work

Use the P0 table in `metroplex_tasks.md` for details. The major open acceptance
items at handoff are:

1. Separate wall time, displayed clock, economic calendar, and vehicle physics;
   validate real-time 1x through the fastest simulation speed.
2. Complete the real-UI rail path: two stops, line, depot, moving train, save,
   restart, and continue.
3. Run the current HEAD strict three-run performance gate and a 60-minute soak.
4. Improve synchronized-construction 1% low to a stable 60 FPS target.
5. Produce final store-quality city screenshots and finish screenshot mode.
6. Define generation/save migration rules for parcel merge/split stale handles.

## Testing policy

A feature is not complete merely because its implementation exists. Use, in
order: unit/CTest logic gate, deterministic scenario and text artifact, fixed
camera capture at state boundaries, then one short real-UI E2E when input focus
or WebView composition genuinely requires it. Do not repeat the same manual GUI
test when a text or screenshot artifact can answer the question.

## Documentation caveat

`metroplex_tasks.md` contains valuable implementation history, but some dated
execution-order and Steam-screenshot language is historical. Its P0 status table,
unchecked items, recent commits, this handoff, and actual Git state take priority.
Legacy scripts that default to `build\release` or `build\web-ui` are not the
canonical product gate; invoke their underlying target from `web-ui-release` or
update them before relying on the result.
