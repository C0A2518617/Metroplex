[CmdletBinding()]
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build\web-ui-release'),
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\out\Metroplex'),
    [switch]$Demo
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildRoot = (Resolve-Path -LiteralPath $BuildDir).Path
$packageRoot = [System.IO.Path]::GetFullPath($OutputDir)
$allowedOutputRoot = [System.IO.Path]::GetFullPath((Join-Path $repo 'out'))
if ($packageRoot -eq $allowedOutputRoot -or
    -not $packageRoot.StartsWith($allowedOutputRoot + [System.IO.Path]::DirectorySeparatorChar,
        [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Release output must be a child of $allowedOutputRoot"
}
$cache = Join-Path $buildRoot 'CMakeCache.txt'
if (-not (Test-Path -LiteralPath $cache -PathType Leaf)) {
    throw "Missing configured web-ui-release build: $cache"
}
$cacheText = Get-Content -LiteralPath $cache -Raw
if ($cacheText -notmatch '(?m)^METROPLEX_ENABLE_WEB_UI:BOOL=ON\r?$' -or
    $cacheText -notmatch '(?m)^CMAKE_BUILD_TYPE:STRING=Release\r?$') {
    throw 'Release packages require the configured web-ui-release preset'
}
$buildConfig = if ($Demo) { 'Demo Release' } else { 'Release' }
$bin = Join-Path $buildRoot 'bin'
$exe = Join-Path $bin 'metroplex.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing Release executable: $exe" }

foreach ($directory in @('shaders', 'assets', 'web_ui')) {
    if (-not (Test-Path -LiteralPath (Join-Path $bin $directory) -PathType Container)) {
        throw "Missing staged web-ui-release directory: $directory"
    }
}

if (Test-Path -LiteralPath $packageRoot) {
    Remove-Item -LiteralPath $packageRoot -Recurse -Force
}
New-Item -ItemType Directory -Path $packageRoot | Out-Null
Copy-Item -LiteralPath $exe -Destination (Join-Path $packageRoot 'metroplex.exe')
foreach ($directory in @('shaders', 'assets')) {
    Copy-Item -LiteralPath (Join-Path $bin $directory) -Destination $packageRoot -Recurse
}
$packagedWebUi = Join-Path $packageRoot 'web_ui'
New-Item -ItemType Directory -Path $packagedWebUi | Out-Null
foreach ($file in @('final.html', 'bg.jpg', 'runtime.js', 'localization.js',
        'web_icons.js', 'REACT-LICENSE.txt')) {
    Copy-Item -LiteralPath (Join-Path $bin "web_ui\$file") -Destination $packagedWebUi
}
foreach ($directory in @('app', 'icons', 'legacy', 'styles')) {
    Copy-Item -LiteralPath (Join-Path $bin "web_ui\$directory") -Destination $packagedWebUi -Recurse
}
New-Item -ItemType Directory -Path (Join-Path $packageRoot 'licenses') -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $repo 'third_party\tabler-icons\LICENSE') -Destination (Join-Path $packageRoot 'licenses\Tabler-Icons-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $bin 'WebView2-LICENSE.txt') -Destination (Join-Path $packageRoot 'licenses\WebView2-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $bin 'WebView2-NOTICE.txt') -Destination (Join-Path $packageRoot 'licenses\WebView2-NOTICE.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\audio_sources\PROVENANCE.md') -Destination (Join-Path $packageRoot 'licenses\Audio-Provenance.txt') -Force

$buildInfo = Get-Content -LiteralPath (Join-Path $repo 'engine\shipping\build_info.h') -Raw
if ($buildInfo -notmatch 'build_version\s*=\s*"([^"]+)"') {
    throw 'Could not read build_version from engine/shipping/build_info.h'
}
$buildVersion = $Matches[1]
@("Metroplex", "BuildVersion=$buildVersion", "Configuration=$buildConfig", "Platform=Windows 11 x64", "Assets=relative to executable") |
    Set-Content -LiteralPath (Join-Path $packageRoot 'VERSION.txt')
@(
    "Metroplex third-party and asset provenance",
    "Tabler Icons: UI glyph source artwork, MIT License; see licenses/Tabler-Icons-LICENSE.txt.",
    "Microsoft Edge WebView2: embedded UI host; see licenses/WebView2-LICENSE.txt and licenses/WebView2-NOTICE.txt.",
    "React: player UI runtime; see web_ui/REACT-LICENSE.txt.",
    "Sound Effect Lab: identified ambient sources used under its commercial application terms; see licenses/Audio-Provenance.txt.",
    "Only the compiled Metroplex UI icon atlas is shipped; source SVG files are development inputs.",
    "Generated/project runtime texture provenance is recorded in assets/textures/buildings/textures.manifest."
) | Set-Content -LiteralPath (Join-Path $packageRoot 'THIRD_PARTY_NOTICES.txt')

& (Join-Path $PSScriptRoot 'validate_package.ps1') -PackageDir $packageRoot
Write-Output "Portable package ready: $packageRoot"
