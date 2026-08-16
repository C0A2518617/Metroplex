[CmdletBinding()]
param(
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build\release'),
    [string]$OutputDir = (Join-Path $PSScriptRoot '..\out\Metroplex'),
    [switch]$Demo
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildConfig = if ($Demo) { 'Demo Release' } else { 'Release' }
$exe = Join-Path $BuildDir 'bin\metroplex.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "Missing Release executable: $exe" }

if (Test-Path -LiteralPath $OutputDir) { Remove-Item -LiteralPath $OutputDir -Recurse -Force }
New-Item -ItemType Directory -Path $OutputDir | Out-Null
Copy-Item -LiteralPath $exe -Destination (Join-Path $OutputDir 'metroplex.exe')
New-Item -ItemType Directory -Path (Join-Path $OutputDir 'shaders') -Force | Out-Null
Copy-Item -Path (Join-Path $BuildDir 'bin\shaders\*.cso') -Destination (Join-Path $OutputDir 'shaders')
New-Item -ItemType Directory -Path (Join-Path $OutputDir 'assets\buildings') -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $OutputDir 'assets\textures\buildings') -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $OutputDir 'assets\ui\icons') -Force | Out-Null
New-Item -ItemType Directory -Path (Join-Path $OutputDir 'licenses') -Force | Out-Null
Copy-Item -Path (Join-Path $repo 'assets_source\buildings\*.mtx') -Destination (Join-Path $OutputDir 'assets\buildings')
Copy-Item -Path (Join-Path $repo 'assets_source\textures\buildings\*') -Destination (Join-Path $OutputDir 'assets\textures\buildings')
Copy-Item -LiteralPath (Join-Path $repo 'assets_source\textures\buildings\textures.manifest') -Destination (Join-Path $OutputDir 'assets\textures\buildings\textures.manifest') -Force
Copy-Item -LiteralPath (Join-Path $BuildDir 'bin\assets\ui\icons\metroplex_ui_icons.masset') -Destination (Join-Path $OutputDir 'assets\ui\icons\metroplex_ui_icons.masset') -Force
Copy-Item -LiteralPath (Join-Path $repo 'third_party\tabler-icons\LICENSE') -Destination (Join-Path $OutputDir 'licenses\Tabler-Icons-LICENSE.txt') -Force
@("Metroplex", "BuildVersion=1.0.0", "Configuration=$buildConfig", "Assets=relative to executable") | Set-Content -LiteralPath (Join-Path $OutputDir 'VERSION.txt')
@(
    "Metroplex third-party and asset provenance",
    "Tabler Icons: UI glyph source artwork, MIT License; see licenses/Tabler-Icons-LICENSE.txt.",
    "Only the compiled Metroplex UI icon atlas is shipped; source SVG files are development inputs.",
    "Other runtime assets are project-authored or user-provided workplace textures; see assets/textures/buildings/textures.manifest."
) | Set-Content -LiteralPath (Join-Path $OutputDir 'THIRD_PARTY_NOTICES.txt')

& (Join-Path $PSScriptRoot 'validate_package.ps1') -PackageDir $OutputDir
Write-Output "Portable package ready: $OutputDir"
