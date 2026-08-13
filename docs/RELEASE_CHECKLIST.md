# Release Checklist

- [ ] Debug, Release, and Demo Release configure/build.
- [ ] Debug and Release CTest pass, including DX12 smoke.
- [ ] Package validation passes with no source or absolute developer paths.
- [ ] Launch from a copied package directory with a different working directory.
- [ ] Main Menu: Continue, New Game, Load Game, Settings, Credits, Quit.
- [ ] Pause Menu: Resume, Save, Load, Settings, Return to Main Menu, Quit.
- [ ] Settings persist across restart; invalid settings fall back to defaults.
- [ ] Save, autosave, atomic replacement, backup recovery, and corrupted-save UX.
- [ ] Fresh-process `--validate-save` load and Demo ending/Full continuation.
- [ ] 10,000-tick, repeated save/load, Release CPU/GPU/memory benchmarks.
- [ ] Credits/provenance and build version are present in the package.
