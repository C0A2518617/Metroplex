# Shipping

Configure a Release build, then run `scripts/package_release.ps1`. The package contains `metroplex.exe`, runtime `assets/`, a build version file, and third-party/provenance notices. Asset lookup starts at the executable directory, so the working directory is irrelevant. User saves, settings, and logs are written below the platform user-data directory (`%LOCALAPPDATA%/Metroplex` on Windows).

`scripts/validate_package.ps1` checks the executable, Web UI, notices, relative asset manifest, every manifest texture, generated-effect SHA-256 values, and developer-only absolute paths. The application also supports `--validate-save=<path>` for a fresh-process save read.
