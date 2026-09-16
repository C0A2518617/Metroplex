# Steamworks integration — 2026-09-14

App ID: **5143900**. External SDK supplied by the developer:
`D:/Download/steamworks_sdk_165/sdk` (SDK 1.65).
The SDK itself is not copied into the repository or committed.

## Verified

- Mandatory `web-ui-release` build with the SDK enabled succeeded.
- Full mandatory web-ui-release regression suite passed **73/73** (319.67 seconds), including achievement rules/outbox, SDK-free stub lifecycle, linked runtime lifecycle, save compatibility and live rendering tests.
- After final callback/logging and benchmark eligibility guards, the mandatory build passed again and the targeted achievement/Steam/core/benchmark/UI-ready/DX12 tests passed **7/7**.
- Read-only live probe: initialization, matching App ID and account license succeeded (exit 0).
- The client reported **0 visible achievements**. This does not inspect unpublished Steamworks dashboard drafts.
- `SetAchievement` and `StoreStats` are now implemented for eligible gameplay. They have **not** been exercised against a real Steam account in these tests. No reset, clear, stat mutation or administrative API is used.
- An account ID is held only in memory to stop syncing if the Steam account changes. It is not persisted or logged by the game. Steam's own initialization diagnostics can contain an account ID; avoid sharing raw SDK stderr.

## Build

```powershell
cmake --preset web-ui-release -DMETROPLEX_ENABLE_STEAM=ON -DMETROPLEX_STEAM_SDK_ROOT=D:/Download/steamworks_sdk_165/sdk
.\build.bat build
```

These choices are local CMake cache settings; SDK paths are not hard-coded in project files.
Standalone builds use `-DMETROPLEX_ENABLE_STEAM=OFF` and do not require SDK headers/libraries.
The optional library isolates Steam from the simulation core.

## Runtime

- Normal launch remains standalone. `--steam` explicitly opts into initialization and callback pumping.
- `--steam-probe` initializes, checks the App ID/license, reads achievement count and exits before creating a game window or loading a city.
- Missing client/license or wrong App ID produces a diagnostic; `--steam` continues standalone, while the probe returns exit 7.
- Shutdown is RAII-managed, including exceptions and early returns.
- SDK 1.65 synchronizes current stats before startup; its `RequestCurrentStats` API has been removed. Do not reintroduce that legacy call.
- Read-only `achievement_state(api_name)` distinguishes unavailable, locked and unlocked. Unknown or invalid names are never reported as successfully unlocked.
- Run `scripts/play_steam.bat` for an opt-in development launch. New Standard games record local achievements without Steam as well.
- Steamworks launch configuration must pass `--steam` for the shipping Steam build; this dashboard setting has not been changed here.

For direct development launches, use `build/web-ui-release/steam-dev` as the working directory.
CMake generates **only there** a `steam_appid.txt` containing 5143900. Launch `../bin/metroplex.exe --steam-probe` or `../bin/metroplex.exe --steam` from that directory while Steam is running.

The release packager includes `steam_api64.dll` when enabled. The package validator rejects development `steam_appid.txt` files. No SDK headers, .lib files or development working directory should ship.

## Implemented achievements

The append-only catalog is `engine/game/achievement_catalog.h`. Population milestones are 100 / 1,000 / 10,000 / 100,000 / 1M / 10M / 80M.
Three more achievements reward the existing service, rail and traffic programmes. After the City milestone, each requires 3 consecutive game months of its threshold **and** sustainable finances (cash >= 0, fiscal stress < 0.65, no unfunded expenditure). Rail uses the current ridership indicator, not a claimed daily passenger count. Traffic uses maximum road V/C <= 0.70. Local unlocks appear in City Feed.

### Eligibility and persistence

- Only a fresh Standard city created through New Game is explicitly eligible. All difficulties are eligible; population fixtures with cash overrides, Sandbox and Demo are not.
- Startup arguments are fail-closed: only no arguments, `--steam`, and `--borderless` are accepted for achievement gameplay. Other switches disable new-city eligibility and Steam submission. The separate benchmark executable always disables achievement gameplay.
- GameSession save format is now v7. It appends eligibility and earned bits without changing the previous fields. v1–v6 saves still load but default to ineligible because their origin cannot be verified. Existing 80M showcase saves do not award achievements.
- Earned bits latch across population decline and survive save/load. Save the city to retain offline unlocks; reopening that eligible save with Steam enabled queues them even while paused. There is no separate global offline profile and no retroactive award for deleting/losing an unsaved city.
- This is provenance protection, not anti-tamper/anti-cheat security. Local save editing is not cryptographically prevented.

### Synchronization

- Unknown definitions stay pending; they are not mistaken for locked-but-registered achievements or successful unlocks.
- A successful SetAchievement or GetAchievement only reflects the client's cache. Confirmation requires a successful `UserStatsStored_t` for this App ID.
- Failed Set/Store requests and failure callbacks retry at a 30-second cadence while online. New achievements are batched behind any in-flight request.
- Steam's store callback has no request ID. If a callback never arrives, no second batch is sent in that process: saved intent is replayed on the next launch. This avoids falsely confirming a later batch with an old callback.
- Account changes disable further writes until restart. No reset or clear operation is provided.
- Automated tests use a fake sync backend or disabled Steam runtime and cannot change Steam account state.

## Registration bundle and remaining external steps

Open [achievement preview](steam_achievements/index.html). It contains Japanese/English titles and descriptions, with unlocked/locked badges. [registration.json](steam_achievements/registration.json) is a **reference for registration, not a Steamworks bulk-import format**. The `icons` folder contains twenty 256×256 RGB PNGs and editable SVG sources. Regenerate using `python3 scripts/generate_steam_achievements.py` (Pillow required); generation is offline and does not access Steam.

1. Register the 10 exact `MP_*` API names, client-set visibility, localized names/descriptions and icon pairs for App 5143900 in Steamworks. The desired `hidden` value is false for each.
2. Review and publish that schema, and configure the launch option `--steam`.
3. Verify a genuine new Standard city reaches population 100, shows the local notification, unlocks `MP_FIRST_100` in Steam and remains unlocked after restart. Also verify offline-save/online-reload and Sandbox exclusion on the intended testing account. Resets require separate explicit approval.

**Dashboard registration and publication are not done.** The computer-use browser runtime failed to initialize even after reset, so no dashboard settings were changed. Live account unlock/persistence and shipping-package validation remain unverified. This is an implemented and locally tested integration, not yet an end-to-end accepted Steam achievements release.
