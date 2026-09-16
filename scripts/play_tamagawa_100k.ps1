param([switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (-not $SkipBuild) {
    & "$root/build.bat" build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed' }
}
$output = Join-Path $root 'build/web-ui-release/tamagawa100k'
New-Item -ItemType Directory -Force -Path $output | Out-Null
Push-Location $root
try {
    & "$root/build/web-ui-release/bin/metroplex.exe" '--play-city=100000' `
        '--flat-terrain' '--time-of-day=16.8' "--play-city-save=$output/tamagawa100k.city"
} finally { Pop-Location }
