[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$PackageDir,
    [ValidateSet('Full', 'Demo')][string]$ExpectedEdition,
    [switch]$SteamRequired
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path $PackageDir).Path
. (Join-Path $PSScriptRoot 'build_identity.ps1')
$binaryIdentity = Read-MetroplexBuildIdentity -Executable (Join-Path $root 'metroplex.exe')
$releaseManifestPath = Join-Path $root 'RELEASE_MANIFEST.json'
if (-not (Test-Path -LiteralPath $releaseManifestPath -PathType Leaf)) {
    throw 'Missing release manifest'
}
$releaseManifest = Get-Content -LiteralPath $releaseManifestPath -Raw | ConvertFrom-Json
if ($releaseManifest.schema -ne 2 -or -not $releaseManifest.buildIdentity) {
    throw 'Release manifest is missing executable build identity'
}
foreach ($field in @('edition', 'steam', 'webUi', 'configuration')) {
    if ($binaryIdentity.$field -cne $releaseManifest.buildIdentity.$field) {
        throw "Release manifest and executable disagree on ${field}"
    }
}
if ($binaryIdentity.configuration -ne 'Release' -or $binaryIdentity.webUi -ne 'ON') {
    throw 'Package executable must be Release with Web UI enabled'
}
if ($ExpectedEdition -and $binaryIdentity.edition -ne $ExpectedEdition) {
    throw "Expected $ExpectedEdition package contains a $($binaryIdentity.edition) executable"
}
if ($SteamRequired -and $binaryIdentity.steam -ne 'ON') {
    throw 'Steam-required package contains an executable built without the Steamworks SDK'
}
$expectedConfiguration = if ($binaryIdentity.edition -eq 'Demo') { 'Demo Release' } else { 'Release' }
if ($releaseManifest.configuration -ne $expectedConfiguration -or
    $releaseManifest.dependencies.steamworks.enabled -ne ($binaryIdentity.steam -eq 'ON')) {
    throw 'Release manifest labels disagree with executable build identity'
}
$versionText = Get-Content -LiteralPath (Join-Path $root 'VERSION.txt') -Raw
if ($versionText -notmatch "(?m)^Configuration=$([regex]::Escape($expectedConfiguration))`r?$" -or
    $versionText -notmatch "(?m)^Edition=$($binaryIdentity.edition)`r?$" -or
    $versionText -notmatch "(?m)^Steam=$($binaryIdentity.steam)`r?$") {
    throw 'VERSION.txt labels disagree with executable build identity'
}
if (Get-ChildItem -LiteralPath $root -Recurse -File -Filter 'steam_appid.txt') {
    throw 'Development steam_appid.txt must not be shipped'
}
$required = @(
    'metroplex.exe',
    'VERSION.txt',
    'THIRD_PARTY_NOTICES.txt',
    'RELEASE_MANIFEST.json',
    'SUPPORT.md',
    'KNOWN_ISSUES.md',
    'CITY_NETWORKS.md',
    'licenses\Third-Party-Notices.md',
    'licenses\Tabler-Icons-LICENSE.txt',
    'licenses\WebView2-LICENSE.txt',
    'licenses\WebView2-NOTICE.txt',
    'licenses\Audio-Provenance.txt',
    'licenses\VOICEVOX-Core-LICENSE.txt',
    'licenses\VOICEVOX-Models-TERMS.txt',
    'licenses\VOICEVOX-ONNX-TERMS.txt',
    'licenses\Open-JTalk-Dictionary-COPYING.txt',
    'shaders\basic_vs.cso',
    'shaders\foliage_instanced_vs.cso',
    'shaders\foliage_billboard_vs.cso',
    'shaders\foliage_billboard_ps.cso',
    'shaders\foliage_transition_ps.cso',
    'shaders\basic_ps.cso',
    'shaders\overview_road_ps.cso',
    'shaders\authored_opaque_ps.cso',
    'shaders\terrain_shadow_ps.cso',
    'shaders\opaque_overlay_ps.cso',
    'shaders\opaque_overlay_depth_ps.cso',
    'shaders\transparent_overlay_ps.cso',
    'shaders\foliage_depth_ps.cso',
    'shaders\building_vs.cso',
    'shaders\building_ps.cso',
    'shaders\ui_vs.cso',
    'shaders\ui_ps.cso',
    'web_ui\final.html',
    'web_ui\runtime.js',
    'web_ui\legacy\city-networks.js',
    'web_ui\legacy\regional-network.js',
    'web_ui\localization.js',
    'web_ui\locales_bundle.js',
    'web_ui\app\metroplex-ui.js',
    'web_ui\app\metroplex-ui.css',
    'web_ui\REACT-LICENSE.txt',
    'assets\audio\ambient\quiet_residential.wav',
    'assets\audio\ambient\city_road.wav',
    'assets\audio\ambient\metropolis.wav',
    'assets\audio\sfx\click.wav',
    'assets\audio\sfx\level_crossing.wav',
    'assets\audio\sfx\train_running_bed.wav',
    'assets\audio\sfx\generated.manifest',
    'assets\audio\rail\voice_approach.wav',
    'assets\audio\rail\voice_boarding.wav',
    'assets\audio\rail\voice_door_closing.wav',
    'assets\buildings\detached_house.mtx',
    'assets\materials\buildings.manifest',
    'assets\geodata\japan_national.mjp',
    'assets\geodata\required_runtime_files.txt',
    'assets\textures\buildings\textures.manifest',
    'assets\textures\roads\terrain_meadow_lowland_03.png',
    'assets\textures\roads\terrain_shore_alluvium_02.png',
    'assets\textures\roads\terrain_japanese_beach_sand_01.png',
    'assets\textures\roads\foliage_black_pine_spray_01.png',
    'assets\textures\roads\terrain_rock_weathered_01.png',
    'assets\textures\roads\terrain_dry_grass_01.png',
    'assets\textures\roads\terrain_soil_hillside_01.png',
    'assets\textures\roads\terrain_forest_floor_01.png',
    'assets\textures\roads\terrain_scree_angular_01.png',
    'assets\textures\roads\terrain_materials_20260922.provenance.txt',
    'assets\ui\icons\metroplex_ui_icons.masset'
)
foreach ($file in $required) { if (-not (Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) { throw "Missing package file: $file" } }
$thirdPartyNotices = Get-Content -LiteralPath (Join-Path $root 'licenses\Third-Party-Notices.md') -Raw
if ($thirdPartyNotices -notmatch 'FreeType' -or $thirdPartyNotices -notmatch 'RmlUi') {
    throw 'Third-Party-Notices.md is missing required FreeType or RmlUi attributions'
}
& python3 (Join-Path $PSScriptRoot 'runtime_assets.py') --runtime $root --package
if ($LASTEXITCODE -ne 0) { throw 'Runtime asset inventory validation failed' }
if (Test-Path -LiteralPath (Join-Path $root 'nvngx_dlss.dll') -PathType Leaf) {
    if (-not (Test-Path -LiteralPath (Join-Path $root 'licenses\NVIDIA-DLSS-LICENSE.txt') -PathType Leaf)) {
        throw 'Package ships nvngx_dlss.dll without licenses\NVIDIA-DLSS-LICENSE.txt'
    }
}
$nonCsoShaders = Get-ChildItem -LiteralPath (Join-Path $root 'shaders') -Recurse -File |
    Where-Object { $_.Extension.ToLowerInvariant() -ne '.cso' }
if ($nonCsoShaders) { throw 'Package shaders directory contains non-.cso files' }
& python3 (Join-Path $PSScriptRoot 'verify_bc7_textures.py') --runtime $root
if ($LASTEXITCODE -ne 0) { throw 'BC7 texture completeness validation failed' }
$requiredGeodata = @(Get-Content -LiteralPath (Join-Path $root 'assets\geodata\required_runtime_files.txt'))
if ($requiredGeodata.Count -eq 0) { throw 'Required geodata manifest is empty' }
foreach ($name in $requiredGeodata) {
    if ($name -cnotmatch '^[A-Za-z0-9_]+\.mjp$' -or
        -not (Test-Path -LiteralPath (Join-Path $root "assets\geodata\$name") -PathType Leaf)) {
        throw "Missing or invalid required geodata: $name"
    }
}
$manifest = Get-Content -LiteralPath (Join-Path $root 'assets\textures\buildings\textures.manifest')
foreach ($line in $manifest) {
    if ($line -like 'texture|*') {
        $fields = $line.Split('|')
        if (($fields.Count -ne 8 -and $fields.Count -ne 9) -or
            ($fields.Count -eq 9 -and $fields[8] -notmatch '^(512|1024|2048)$')) {
            throw "Invalid texture provenance record: $line"
        }
        if ($fields[5] -match '^(unknown|unspecified)$' -or
            $fields[6] -match '^(unknown|unspecified)$' -or
            $fields[7] -match '^(unknown|unspecified)$') {
            throw "Unresolved texture provenance: $($fields[2])"
        }
        $texture = Join-Path $root ('assets\textures\buildings\' + $fields[3])
        if (-not (Test-Path -LiteralPath $texture -PathType Leaf)) { throw "Missing texture: $($fields[3])" }
    }
}
$audioProvenance = Get-Content -LiteralPath (Join-Path $root 'licenses\Audio-Provenance.txt') -Raw
$generatedSfxManifest = Get-Content -LiteralPath (Join-Path $root 'assets\audio\sfx\generated.manifest')
if ($generatedSfxManifest.Count -ne 9) {
    throw "Expected 9 generated SFX records, found $($generatedSfxManifest.Count)"
}
foreach ($line in $generatedSfxManifest) {
    $fields = $line.Split('|')
    if ($fields.Count -ne 4 -or $fields[0] -ne 'file' -or
        $fields[2] -notmatch '^[A-F0-9]{64}$' -or
        $fields[3] -ne 'Metroplex procedural generator v1') {
        throw "Invalid generated SFX provenance record: $line"
    }
    if ([System.IO.Path]::GetFileName($fields[1]) -ne $fields[1]) {
        throw "Generated SFX record contains a path: $($fields[1])"
    }
    $effect = Join-Path $root ('assets\audio\sfx\' + $fields[1])
    if (-not (Test-Path -LiteralPath $effect -PathType Leaf)) {
        throw "Missing generated SFX: $($fields[1])"
    }
    $actualHash = (Get-FileHash -LiteralPath $effect -Algorithm SHA256).Hash
    if ($actualHash -ne $fields[2]) {
        throw "Generated SFX hash mismatch: $($fields[1])"
    }
}
$textExtensions = @('.txt', '.md', '.html', '.js', '.json', '.css',
    '.manifest', '.xml', '.csv', '.toml')
$absolute = Get-ChildItem -LiteralPath $root -Recurse -File |
    Where-Object { $textExtensions -contains $_.Extension.ToLowerInvariant() } |
    Select-String -Pattern '[A-Za-z]:\\Users\\|[A-Za-z]:\\Program Files\\'
if ($absolute) { throw 'Package contains a developer-only absolute path' }
$sourceSvg = Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*.svg'
if ($sourceSvg) { throw 'Package contains development SVG icon sources instead of only the compiled atlas' }
if (Test-Path -LiteralPath (Join-Path $root 'web_ui\.vite')) {
    throw 'Package contains a development Vite cache'
}
$iconAsset = Join-Path $root 'assets\ui\icons\metroplex_ui_icons.masset'
$iconBytes = [System.IO.File]::ReadAllBytes($iconAsset)
if ($iconBytes.Length -lt 24) { throw 'Packaged UI icon atlas is truncated' }
$containerMagic = [System.BitConverter]::ToUInt32($iconBytes, 0)
$containerVersion = [System.BitConverter]::ToUInt16($iconBytes, 4)
$containerType = [System.BitConverter]::ToUInt16($iconBytes, 6)
$payloadBytes = [System.BitConverter]::ToUInt64($iconBytes, 8)
$payloadMagic = [System.BitConverter]::ToUInt32($iconBytes, 16)
$payloadVersion = [System.BitConverter]::ToUInt16($iconBytes, 20)
if ($containerMagic -ne 0x584C504D -or $containerVersion -ne 1 -or $containerType -ne 6) {
    throw 'Packaged UI icon atlas has an invalid MPLX header or asset type'
}
if ($payloadBytes -ne ($iconBytes.Length - 16) -or $payloadMagic -ne 0x4149554D -or $payloadVersion -ne 1) {
    throw 'Packaged UI icon atlas payload header or size is invalid'
}
if ($audioProvenance -match 'BLOCKED FOR PUBLIC RELEASE') {
    throw 'Audio provenance still contains files blocked for public release'
}
if ($binaryIdentity.steam -eq 'ON') {
    if ($releaseManifest.dependencies.steamworks.appId -ne 5143900 -or
        -not (Test-Path -LiteralPath (Join-Path $root 'steam_api64.dll') -PathType Leaf)) {
        throw 'Steam-enabled package requires App ID 5143900 and steam_api64.dll'
    }
} elseif (Test-Path -LiteralPath (Join-Path $root 'steam_api64.dll') -PathType Leaf) {
    throw 'Steam-disabled package contains steam_api64.dll'
}
if (-not $releaseManifest.version -or
    $releaseManifest.dependencies.webView2.sha256 -notmatch '^[A-F0-9]{64}$') {
    throw 'Release manifest is missing versioned dependency identity'
}
foreach ($artifact in $releaseManifest.artifacts) {
    $artifactPath = [System.IO.Path]::GetFullPath((Join-Path $root $artifact.path))
    if (-not $artifactPath.StartsWith($root + [System.IO.Path]::DirectorySeparatorChar,
            [System.StringComparison]::OrdinalIgnoreCase) -or
        -not (Test-Path -LiteralPath $artifactPath -PathType Leaf)) {
        throw "Release manifest points outside or to a missing artifact: $($artifact.path)"
    }
    $actualHash = (Get-FileHash -LiteralPath $artifactPath -Algorithm SHA256).Hash
    if ($actualHash -ne $artifact.sha256) {
        throw "Release artifact hash mismatch: $($artifact.path)"
    }
}
Write-Output (@{ package = $root; required = $required.Count; manifest_entries = ($manifest | Where-Object { $_ -like 'texture|*' }).Count; status = 'PASS' } | ConvertTo-Json -Compress)
