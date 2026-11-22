[CmdletBinding()]
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build\web-ui-release'),
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\out\Metroplex'),
    [switch]$Demo,
    [switch]$SteamRequired
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'build_identity.ps1')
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
$cacheIdentity = Read-MetroplexCacheIdentity -Cache $cache
if ($cacheIdentity.webUi -ne 'ON' -or $cacheIdentity.configuration -ne 'Release' -or
    $cacheIdentity.sourceRoot -ne $repo) {
    throw 'Release packages require the configured web-ui-release preset'
}
$requestedEdition = if ($Demo) { 'Demo' } else { 'Full' }
$buildConfig = if ($Demo) { 'Demo Release' } else { 'Release' }
$bin = Join-Path $buildRoot 'bin'
$exe = Join-Path $bin 'metroplex.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing Release executable: $exe" }
$binaryIdentity = Read-MetroplexBuildIdentity -Executable $exe
foreach ($field in @('edition', 'steam', 'webUi', 'configuration')) {
    if ($binaryIdentity.$field -cne $cacheIdentity.$field) {
        throw "Build cache and executable disagree on ${field}: cache=$($cacheIdentity.$field), executable=$($binaryIdentity.$field)"
    }
}
if ($binaryIdentity.edition -ne $requestedEdition) {
    throw "Requested $requestedEdition package contains a $($binaryIdentity.edition) executable"
}
if ($SteamRequired -and $binaryIdentity.steam -ne 'ON') {
    throw 'Steam-required package contains an executable built without the Steamworks SDK'
}
$steamEnabled = $binaryIdentity.steam -eq 'ON'

foreach ($directory in @('shaders', 'assets', 'web_ui')) {
    if (-not (Test-Path -LiteralPath (Join-Path $bin $directory) -PathType Container)) {
        throw "Missing staged web-ui-release directory: $directory"
    }
}

# Packaging requires current complete LOD evaluation (rejection safely uses source
# geometry). This read-only check neither runs captures nor manufactures a proof.
& python3 (Join-Path $PSScriptRoot 'compile_lod_assets.py') --build-dir $buildRoot --verify-only
if ($LASTEXITCODE -ne 0) { throw 'Run build.bat verify-release before packaging: LOD evidence is stale or unavailable' }

if (Test-Path -LiteralPath $packageRoot) {
    Remove-Item -LiteralPath $packageRoot -Recurse -Force
}
New-Item -ItemType Directory -Path $packageRoot | Out-Null
Copy-Item -LiteralPath $exe -Destination (Join-Path $packageRoot 'metroplex.exe')
if ($steamEnabled) {
    # The SDK remains outside the repository/package; only its runtime ships.
    Copy-Item -LiteralPath (Join-Path $bin 'steam_api64.dll') -Destination $packageRoot
}
$dlssRuntime = Join-Path $bin 'nvngx_dlss.dll'
$dlssLicense = Join-Path $bin 'NVIDIA_DLSS_LICENSE.txt'
$dlssShipped = Test-Path -LiteralPath $dlssRuntime -PathType Leaf
if ($dlssShipped) {
    Copy-Item -LiteralPath $dlssRuntime -Destination (Join-Path $packageRoot 'nvngx_dlss.dll')
}
$packagedShaders = Join-Path $packageRoot 'shaders'
New-Item -ItemType Directory -Path $packagedShaders -Force | Out-Null
Get-ChildItem -LiteralPath (Join-Path $bin 'shaders') -File -Filter '*.cso' |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $packagedShaders }
# One inventory supplies staging, package copying and completeness validation.
# In particular, never copy a stale assets/voicevox or postponed editor archives.
& python3 (Join-Path $PSScriptRoot 'runtime_assets.py') --runtime $bin --copy-to $packageRoot --package
if ($LASTEXITCODE -ne 0) { throw 'Runtime asset inventory validation failed' }
$worlds = Join-Path $packageRoot 'assets\worlds'
$worldInput = Join-Path $bin 'assets\worlds'
$runtimeTimestamp = (Get-Item -LiteralPath $exe).LastWriteTimeUtc
$requiresBake = @('hachiyo-buildings.mpx','hachiyo-overview-bounds.mpx','hachiyo-initial-details.mpx' | Where-Object {
    $asset = Get-Item -LiteralPath (Join-Path $worldInput $_) -ErrorAction SilentlyContinue
    -not $asset -or $asset.LastWriteTimeUtc -lt $runtimeTimestamp
}).Count -ne 0
if ($requiresBake -and (Test-Path -LiteralPath (Join-Path $worldInput 'hachiyo-landscape.mpx') -PathType Leaf)) {
    & (Join-Path $PSScriptRoot 'bake_hachiyo_world.ps1') -Runtime $bin
}
foreach ($name in 'hachiyo-landscape.mpx','hachiyo-overview-bounds.mpx','hachiyo-buildings.mpx',
    'hachiyo-initial-details.mpx','hachiyo-roads.mpx','hachiyo-roads-near.mpx','hachiyo-roads-medium.mpx') {
    $worldAsset = Join-Path $bin "assets\worlds\$name"
    if (Test-Path -LiteralPath $worldAsset -PathType Leaf) {
        New-Item -ItemType Directory -Path $worlds -Force | Out-Null
        Copy-Item -LiteralPath $worldAsset -Destination $worlds
    }
}
# Prompt sidecars are development inputs, not runtime assets. One retained
# terrain provenance table also needs a portable source-root label.
$packagedTextureRoot = Join-Path $packageRoot 'assets\textures'
Get-ChildItem -LiteralPath $packagedTextureRoot -Recurse -File -Filter '*.prompt.txt' |
    ForEach-Object { Remove-Item -LiteralPath $_.FullName -Force }
$terrainProvenance = Join-Path $packagedTextureRoot 'roads\terrain_materials_20260922.provenance.txt'
if (Test-Path -LiteralPath $terrainProvenance -PathType Leaf) {
    $provenanceText = Get-Content -LiteralPath $terrainProvenance -Raw
    $provenanceText = $provenanceText -replace 'Source artifact under `[^`]+`', 'Source artifact under `assets_source/textures/roads/`'
    Set-Content -LiteralPath $terrainProvenance -Value $provenanceText -Encoding utf8 -NoNewline
}
New-Item -ItemType Directory -Path (Join-Path $packageRoot 'licenses') -Force | Out-Null
# Includes the complete notice for optional statically linked profiling clients.
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY.md') -Destination (Join-Path $packageRoot 'licenses\Third-Party-Notices.md') -Force
Copy-Item -LiteralPath (Join-Path $repo 'third_party\tabler-icons\LICENSE') -Destination (Join-Path $packageRoot 'licenses\Tabler-Icons-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $bin 'WebView2-LICENSE.txt') -Destination (Join-Path $packageRoot 'licenses\WebView2-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $bin 'WebView2-NOTICE.txt') -Destination (Join-Path $packageRoot 'licenses\WebView2-NOTICE.txt') -Force
if ($dlssShipped) {
    if (-not (Test-Path -LiteralPath $dlssLicense -PathType Leaf)) {
        throw "Missing NVIDIA DLSS license alongside nvngx_dlss.dll: $dlssLicense"
    }
    Copy-Item -LiteralPath $dlssLicense -Destination (Join-Path $packageRoot 'licenses\NVIDIA-DLSS-LICENSE.txt') -Force
}
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\audio_sources\PROVENANCE.md') -Destination (Join-Path $packageRoot 'licenses\Audio-Provenance.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'third_party\voicevox\LICENSE') -Destination (Join-Path $packageRoot 'licenses\VOICEVOX-Core-LICENSE.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\voicevox\models\TERMS.txt') -Destination (Join-Path $packageRoot 'licenses\VOICEVOX-Models-TERMS.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\voicevox\onnxruntime\TERMS.txt') -Destination (Join-Path $packageRoot 'licenses\VOICEVOX-ONNX-TERMS.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\voicevox\dict\open_jtalk_dic_utf_8-1.11\COPYING') -Destination (Join-Path $packageRoot 'licenses\Open-JTalk-Dictionary-COPYING.txt') -Force
Copy-Item -LiteralPath (Join-Path $repo 'docs\SUPPORT.md') -Destination (Join-Path $packageRoot 'SUPPORT.md') -Force
Copy-Item -LiteralPath (Join-Path $repo 'docs\KNOWN_ISSUES.md') -Destination (Join-Path $packageRoot 'KNOWN_ISSUES.md') -Force
Copy-Item -LiteralPath (Join-Path $repo 'docs\city_networks.md') -Destination (Join-Path $packageRoot 'CITY_NETWORKS.md') -Force

$buildVersion = (Get-Content -LiteralPath (Join-Path $repo 'VERSION') -Raw).Trim()
if ($buildVersion -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid root VERSION' }
@("Metroplex", "BuildVersion=$buildVersion", "Configuration=$buildConfig", "Edition=$requestedEdition", "Steam=$($binaryIdentity.steam)", "Platform=Windows 11 x64", "Assets=relative to executable") |
    Set-Content -LiteralPath (Join-Path $packageRoot 'VERSION.txt')
@(
    "Metroplex third-party and asset provenance",
    "Tabler Icons: UI glyph source artwork, MIT License; see licenses/Tabler-Icons-LICENSE.txt.",
    "Microsoft Edge WebView2: embedded UI host (Evergreen Runtime required); see licenses/WebView2-LICENSE.txt and licenses/WebView2-NOTICE.txt.",
    $(if ($dlssShipped) { "NVIDIA NGX / DLSS (DLAA): optional anti-aliasing runtime; see licenses/NVIDIA-DLSS-LICENSE.txt." }),
    "React: player UI runtime; see web_ui/REACT-LICENSE.txt.",
    "RmlUi and FreeType: construction UI; see rml_construction/RmlUi-LICENSE.txt and FreeType-LICENSE.txt.",
    "Sound Effect Lab: identified ambient and rail sounds used under its commercial application terms; see licenses/Audio-Provenance.txt.",
    "Rail announcements: VOICEVOX:冥鳴ひまり (style 14). Pre-generated WAV playback; synthesis tools are development-only. Core, model, VOICEVOX ONNX Runtime and Open JTalk dictionary terms remain in licenses/.",
    "Only the compiled Metroplex UI icon atlas is shipped; source SVG files are development inputs.",
    "Generated/project runtime texture provenance is recorded in assets/textures/buildings/textures.manifest.",
    "OpenAI-generated terrain material prompts and provenance: assets/textures/roads/terrain_materials_20260922.provenance.txt.",
    "Japan playable terrain (miniature and 1:1): Created by processing GSI Tiles (elevation tiles: DEM10B and Global Map DEM fallback), Geospatial Information Authority of Japan. Source: https://maps.gsi.go.jp/development/ichiran.html ; terms: https://www.gsi.go.jp/kikakuchousei/kikakuchousei40182.html . The DEM was resampled and the miniature was geographically scaled for gameplay; the GSI did not create these game maps. See assets/geodata/README.md.",
    "PV city scenery for Tokyo and New York: © OpenStreetMap contributors, ODbL 1.0. Source and license: https://www.openstreetmap.org/copyright . The building footprints and transport centerlines were simplified and combined with generated background scenery. See assets/geodata/pv_tokyo.json and assets/geodata/pv_new_york.json."
) | Set-Content -LiteralPath (Join-Path $packageRoot 'THIRD_PARTY_NOTICES.txt')

$cmakeSource = Get-Content -LiteralPath (Join-Path $repo 'CMakeLists.txt') -Raw
$webViewVersionMatch = [regex]::Match($cmakeSource,
    'METROPLEX_WEBVIEW2_SDK_VERSION\s+"([^"]+)"')
$webViewHashMatch = [regex]::Match($cmakeSource, 'URL_HASH SHA256=([A-Fa-f0-9]{64})')
if (-not $webViewVersionMatch.Success -or -not $webViewHashMatch.Success) {
    throw 'Could not read the pinned WebView2 version and SHA-256 from CMakeLists.txt'
}
$webViewVersion = $webViewVersionMatch.Groups[1].Value
$webViewHash = $webViewHashMatch.Groups[1].Value.ToUpperInvariant()
$commit = (& git -C $repo rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0) { $commit = 'unknown' }
$dirty = [bool]((& git -C $repo status --porcelain) -join '')
$packagePrefix = $packageRoot.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
$artifactHashes = @(
    Get-ChildItem -LiteralPath $packageRoot -Recurse -File |
        Sort-Object FullName |
        ForEach-Object {
            [ordered]@{
                path = $_.FullName.Substring($packagePrefix.Length).Replace('\', '/')
                sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
                bytes = $_.Length
            }
        }
)
$releaseManifest = [ordered]@{
    schema = 2
    product = 'Metroplex'
    version = $buildVersion
    configuration = $buildConfig
    buildIdentity = [ordered]@{
        edition = $binaryIdentity.edition
        steam = $binaryIdentity.steam
        webUi = $binaryIdentity.webUi
        configuration = $binaryIdentity.configuration
    }
    platform = 'Windows 11 x64'
    commit = $commit
    dirty = $dirty
    dependencies = [ordered]@{
        webView2 = [ordered]@{ version = $webViewVersion; sha256 = $webViewHash }
        steamworks = [ordered]@{ enabled = $steamEnabled; appId = 5143900 }
    }
    artifacts = $artifactHashes
}
$releaseManifest | ConvertTo-Json -Depth 6 |
    Set-Content -LiteralPath (Join-Path $packageRoot 'RELEASE_MANIFEST.json') -Encoding utf8

& (Join-Path $PSScriptRoot 'validate_package.ps1') -PackageDir $packageRoot `
    -ExpectedEdition $requestedEdition -SteamRequired:$SteamRequired
Write-Output "Portable package ready: $packageRoot"
