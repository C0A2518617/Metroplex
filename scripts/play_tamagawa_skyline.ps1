param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $SkipBuild) {
    & "$root/build.bat" build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed' }
}
# The skyline exists during gameplay, not only while capturing. Use normal Save
# to preserve this city; this launcher never overwrites an existing city file.
Start-Process -FilePath "$root/build/web-ui-release/bin/metroplex.exe" `
    -WorkingDirectory $root -ArgumentList @('--play-city=100000','--flat-terrain',
        '--time-of-day=17.10','--station-skyline','--photo-mode')
