# Release Checklist

Current internal result: 2026-09-08, Metroplex 0.1.0. The checked items refer to
the `web-ui-release` build and evidence recorded in `super_document_astra.md`;
they are not claims about an older development preset.

This list separates repeatable engineering checks from the final checks that need the target hardware or outside participants. Run `scripts/release_candidate.ps1` from a clean checkout to reproduce the internal release candidate.

## Internal release candidate

- [x] Mandatory `web-ui-release` build and Web UI verification pass.
- [x] CTest passes, including DX12 smoke, WebView ready handshake, live save restore, malformed bridge messages, and fatal GPU diagnostics.
- [x] Package validation verifies required files, notices, dependency hashes, artifact hashes, and rejects developer paths.
- [x] Packaged executable launches from a different working directory with isolated `%LOCALAPPDATA%`.
- [x] Main Menu: Continue, New Game, Load Game, Tutorial, Settings, Credits, Quit.
- [x] Pause Menu: Resume, Save, Load, Settings, Return to Main Menu, Quit.
- [x] Settings persist across restart; invalid settings fall back to defaults.
- [x] Save, autosave, atomic replacement, backup recovery, corrupted-save UX, and live restore round-trip pass.
- [x] 50K/200K UI soak covers construction, demolition, autosave, and fresh-process reload.
- [x] Credits, provenance, product version, commit identity, and notices are present in the package.
- [x] Credits & Support exposes the version/build, diagnostic folder, copyable summary, packaged support guide, privacy note, save recovery, contact, and known issues.
- [x] Logs rotate at 4 MiB with three retained generations; settings and standalone world replacement preserve the prior file on failure.
- [x] Texture manifest paths are canonicalized inside the permitted texture root, including link/junction escape rejection.
- [x] Fixture captures are identified as fixtures; user-created Abiko save captures exist separately.

## External release qualification

- [ ] Run 50K and 200K cities for two hours on the minimum supported Windows 11 64-bit PC at 1920×1080 Medium; record average FPS, p99, memory, VRAM, save time, and simulation rate.
- [ ] Check the title, HUD, tutorial, finance, railway, graphs, and settings on a physical display at 150% Windows scaling with no clipping or blocked controls.
- [ ] Have at least five first-time players try the standard start; at least four must establish the first functioning residential area without coaching, and every blocker must be triaged.
- [ ] Review the final store images and copy against a normal player save so that fixture-only population, activity, exposure, or camera setup is not presented as ordinary play.

Evidence is recorded in `super_document_astra.md`, `docs/COMPLETION_REPORT.md`, `docs/VISUAL_GOLDEN_SCENE.md`, `out/p109_*`, `out/p111_abiko_overview.png`, `out/p111_abiko_rail.png`, and the validated package under `out/Metroplex`.
