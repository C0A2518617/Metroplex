[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path $PackageDir).Path
$required = @('metroplex.exe', 'VERSION.txt', 'THIRD_PARTY_NOTICES.txt', 'shaders\basic_vs.cso', 'shaders\basic_ps.cso', 'shaders\building_vs.cso', 'shaders\building_ps.cso', 'shaders\ui_vs.cso', 'shaders\ui_ps.cso', 'assets\textures\buildings\textures.manifest')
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
Write-Output (@{ package = $root; required = $required.Count; manifest_entries = ($manifest | Where-Object { $_ -like 'texture|*' }).Count; status = 'PASS' } | ConvertTo-Json -Compress)
