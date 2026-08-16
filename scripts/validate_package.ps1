[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path $PackageDir).Path
$required = @(
    'metroplex.exe',
    'VERSION.txt',
    'THIRD_PARTY_NOTICES.txt',
    'licenses\Tabler-Icons-LICENSE.txt',
    'shaders\basic_vs.cso',
    'shaders\basic_ps.cso',
    'shaders\building_vs.cso',
    'shaders\building_ps.cso',
    'shaders\ui_vs.cso',
    'shaders\ui_ps.cso',
    'assets\textures\buildings\textures.manifest',
    'assets\ui\icons\metroplex_ui_icons.masset'
)
foreach ($file in $required) { if (-not (Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) { throw "Missing package file: $file" } }
$manifest = Get-Content -LiteralPath (Join-Path $root 'assets\textures\buildings\textures.manifest')
foreach ($line in $manifest) {
    if ($line -like 'texture|*') {
        $fields = $line.Split('|'); $texture = Join-Path $root ('assets\textures\buildings\' + $fields[3])
        if (-not (Test-Path -LiteralPath $texture -PathType Leaf)) { throw "Missing texture: $($fields[3])" }
    }
}
$absolute = Get-ChildItem -LiteralPath $root -Recurse -File | Select-String -Pattern 'C:\\Users\\|C:\\Program Files\\|assets_source'
if ($absolute) { throw 'Package contains a developer-only absolute/source path' }
$sourceSvg = Get-ChildItem -LiteralPath $root -Recurse -File -Filter '*.svg'
if ($sourceSvg) { throw 'Package contains development SVG icon sources instead of only the compiled atlas' }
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
Write-Output (@{ package = $root; required = $required.Count; manifest_entries = ($manifest | Where-Object { $_ -like 'texture|*' }).Count; status = 'PASS' } | ConvertTo-Json -Compress)
