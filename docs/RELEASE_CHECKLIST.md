# Release Checklist

- [x] Debug, Release, and Demo Release configure/build.
- [x] Debug and Release CTest pass, including DX12 smoke.
- [x] Package validation passes with no source or absolute developer paths.
- [x] Launch from a copied package directory with a different working directory.
- [x] Main Menu: Continue, New Game, Load Game, Settings, Credits, Quit.
- [x] Pause Menu: Resume, Save, Load, Settings, Return to Main Menu, Quit.
- [x] Settings persist across restart; invalid settings fall back to defaults.
- [x] Save, autosave, atomic replacement, backup recovery, and corrupted-save UX.
- [x] Fresh-process `--validate-save` load and Demo ending/Full continuation.
- [x] 10,000-tick, repeated save/load, Release CPU/GPU/memory benchmarks.
- [x] Credits/provenance and build version are present in the package.

Validation evidence: `docs/COMPLETION_REPORT.md`, `docs/VISUAL_GOLDEN_SCENE.md`,
the `out/visual-golden-*.png` capture set, and the portable package under
`out/Metroplex`.
