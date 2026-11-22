$ErrorActionPreference = 'Continue'

function Show-Tool([string]$Name, [string]$CommandName = $Name, [string[]]$Arguments = @('--version'), [string[]]$FallbackPaths = @()) {
    $command = Get-Command $CommandName -ErrorAction SilentlyContinue
    if (-not $command) {
        foreach ($fallback in $FallbackPaths) {
            if (Test-Path -LiteralPath $fallback) {
                $command = Get-Item -LiteralPath $fallback
                break
            }
        }
    }
    if ($command) {
        $commandPath = if ($command.PSObject.Properties.Name -contains 'Source') { $command.Source } else { $command.FullName }
        $version = try { (& $commandPath @Arguments 2>&1 | Select-Object -First 1) } catch { 'version unavailable' }
        [PSCustomObject]@{ Tool = $Name; Status = 'FOUND'; Path = $commandPath; Version = ([string]$version).Trim() }
    } else {
        [PSCustomObject]@{ Tool = $Name; Status = 'MISSING'; Path = ''; Version = '' }
    }
}

$results = @(
    Show-Tool 'git'
    Show-Tool 'git-lfs'
    Show-Tool 'cmake'
    Show-Tool 'ninja' 'ninja' @('--version') @("$env:LOCALAPPDATA\Microsoft\WinGet\Links\ninja.exe")
    Show-Tool 'python' 'py' @('-3', '--version') @('C:\Windows\py.exe')
    Show-Tool 'code'
    $vcpkgFallbacks = @(
        $(if ($env:VCPKG_ROOT) { Join-Path $env:VCPKG_ROOT 'vcpkg.exe' }),
        $(if ($env:USERPROFILE) { Join-Path $env:USERPROFILE 'tools\vcpkg\vcpkg.exe' })
    ) | Where-Object { $_ }
    Show-Tool 'vcpkg' 'vcpkg' @('version') $vcpkgFallbacks
    Show-Tool 'dxc' 'dxc' @('--version') @('C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\dxc.exe')
    Show-Tool 'blender'
)

$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path -LiteralPath $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null
    $cl = if ($vsPath) { Get-ChildItem -LiteralPath $vsPath -Filter cl.exe -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1 } else { $null }
    $results += [PSCustomObject]@{ Tool = 'MSVC/cl.exe'; Status = $(if ($cl) { 'FOUND' } else { 'MISSING' }); Path = $(if ($cl) { $cl.FullName } else { '' }); Version = '' }
} else {
    $results += [PSCustomObject]@{ Tool = 'MSVC/cl.exe'; Status = 'MISSING'; Path = ''; Version = '' }
}

$sdkRoot = 'C:\Program Files (x86)\Windows Kits\10\bin'
$sdk = if (Test-Path $sdkRoot) { Get-ChildItem -LiteralPath $sdkRoot -Directory | Where-Object Name -Match '^10\.' | Sort-Object Name -Descending | Select-Object -First 1 } else { $null }
$results += [PSCustomObject]@{ Tool = 'Windows SDK'; Status = $(if ($sdk) { 'FOUND' } else { 'MISSING' }); Path = $(if ($sdk) { $sdk.FullName } else { '' }); Version = $(if ($sdk) { $sdk.Name } else { '' }) }

$results += Show-Tool 'pix' 'pixtool' @('--help') @('C:\Program Files\Microsoft PIX\2603.25\pixtool.exe')

# NVIDIA installs several products with different executable names. Accept any
# installed Nsight command-line entry point, including the .bat launcher used by
# older Nsight Compute releases.
$nsightRoot = 'C:\Program Files\NVIDIA Corporation'
$nsightGraphics = if (Test-Path -LiteralPath $nsightRoot) {
    Get-ChildItem -LiteralPath $nsightRoot -Directory -Filter 'Nsight Graphics *' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -Recurse -File -Filter 'ngfx.exe' -ErrorAction SilentlyContinue } |
        Select-Object -First 1
} else { $null }
$nsightCompute = Get-Command 'nv-nsight-cu-cli.bat' -ErrorAction SilentlyContinue
$nsightSystems = if (Test-Path -LiteralPath $nsightRoot) {
    Get-ChildItem -LiteralPath $nsightRoot -Directory -Filter 'Nsight Systems *' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -Recurse -File -Filter 'nsight-sys.exe' -ErrorAction SilentlyContinue } |
        Select-Object -First 1
} else { $null }
$nsightAny = @($nsightGraphics, $nsightCompute, $nsightSystems) | Where-Object { $_ } | Select-Object -First 1
if ($nsightAny) {
    $nsightPath = if ($nsightAny.PSObject.Properties.Name -contains 'Source') { $nsightAny.Source } else { $nsightAny.FullName }
    $results += [PSCustomObject]@{ Tool = 'nsight'; Status = 'FOUND'; Path = $nsightPath; Version = 'NVIDIA Nsight detected' }
} else {
    $results += [PSCustomObject]@{ Tool = 'nsight'; Status = 'MISSING'; Path = ''; Version = '' }
}
$results += [PSCustomObject]@{ Tool = 'nsight-graphics'; Status = $(if ($nsightGraphics) { 'FOUND' } else { 'MISSING' }); Path = $(if ($nsightGraphics) { $nsightGraphics.FullName } else { '' }); Version = '' }
$results += [PSCustomObject]@{ Tool = 'nsight-compute'; Status = $(if ($nsightCompute) { 'FOUND' } else { 'MISSING' }); Path = $(if ($nsightCompute) { $nsightCompute.Source } else { '' }); Version = '' }
$results += [PSCustomObject]@{ Tool = 'nsight-systems'; Status = $(if ($nsightSystems) { 'FOUND' } else { 'MISSING' }); Path = $(if ($nsightSystems) { $nsightSystems.FullName } else { '' }); Version = '' }

$results | Format-Table -AutoSize
if (($results | Where-Object Status -eq 'MISSING').Count -gt 0) {
    Write-Warning 'Some optional or required tools are missing. See README.md and docs/README.md for installation guidance.'
}
