# Shipping

From a clean checkout, run `scripts/release_candidate.ps1`. This is the canonical release path: it builds and tests the mandatory `web-ui-release` preset, creates the portable package, validates it, then launches the packaged executable from another working directory with an isolated user profile. `-AllowDirty` is only for a local rehearsal and the manifest records that state.

The package contains `metroplex.exe`, Web UI files, runtime assets, the generated product version, release manifest, and third-party/provenance notices. Asset lookup starts at the executable directory. Saves, settings, logs, WebView profile data, and fatal diagnostic reports are written below `%LOCALAPPDATA%/Metroplex`.

`VERSION` is the product-version source. `RELEASE_MANIFEST.json` records that version, the Git commit and dirty state, the pinned WebView2 package hash, and SHA-256 hashes of shipped artifacts. `scripts/validate_package.ps1` checks those values, all required files, manifest assets, notices, and developer-only absolute paths. The application also supports `--validate-save=<path>` for a fresh-process save read.

Passing the script completes the internal release candidate. The minimum-PC, physical 150% DPI, first-time-player, and final storefront checks remain in `docs/RELEASE_CHECKLIST.md` and must pass before publishing.
