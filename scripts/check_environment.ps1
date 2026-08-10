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
    Show-Tool 'vcpkg' 'vcpkg' @('version') @('C:\Users\toru3700X\tools\vcpkg\vcpkg.exe')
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
$nsightCandidates = @(
    'nsight', 'nsightgfx', 'nsight-systems', 'nsys',
    'nv-nsight-cu-cli', 'nv-nsight-cu-cli.bat'
)
$nsightCommand = $null
foreach ($candidate in $nsightCandidates) {
    $nsightCommand = Get-Command $candidate -ErrorAction SilentlyContinue
    if ($nsightCommand) { break }
}
if ($nsightCommand) {
    $nsightPath = if ($nsightCommand.PSObject.Properties.Name -contains 'Source') { $nsightCommand.Source } else { $nsightCommand.FullName }
    $results += [PSCustomObject]@{ Tool = 'nsight'; Status = 'FOUND'; Path = $nsightPath; Version = 'launcher detected' }
} else {
    $results += [PSCustomObject]@{ Tool = 'nsight'; Status = 'MISSING'; Path = ''; Version = '' }
}

$results | Format-Table -AutoSize
if (($results | Where-Object Status -eq 'MISSING').Count -gt 0) {
    Write-Warning 'Some optional or required tools are missing. See README.md and docs/BUILDING.md for installation guidance.'
}
