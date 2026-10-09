param(
    [string]$Output = 'out/visual-reviews/villa-dx12',
    [ValidateSet('three-quarter','rear','night','night-rear')]
    [string[]]$Views = @('three-quarter','rear','night','night-rear')
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$artifactsDir = 'C:\Users\toru3700X\.gemini\antigravity\brain\d991da63-63ce-4565-a008-6ba55d54043d'

if (!(Test-Path -LiteralPath $exe)) {
    throw "metroplex.exe not found at $exe"
}

foreach ($view in $Views) {
    $directory = [IO.Path]::GetFullPath((Join-Path $repo "$Output/$view"))
    $profile = Join-Path $directory 'profile'
    New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
    $captureArgs = @(
        "--asset-utility-capture=`"$directory`"",
        '--quality-kind=growable',
        '--quality-index=2',
        '--quality-audit-fit',
        '--time-of-day=12'
    )
    if ($view -like '*rear*') { $captureArgs += '--quality-rear' }
    if ($view -like '*night*') {
        $captureArgs = $captureArgs | Where-Object { $_ -ne '--time-of-day=12' }
        $captureArgs += '--time-of-day=21'
    }

    $savedLocalAppData = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $capture = Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
            -RedirectStandardError (Join-Path $directory 'stderr.log')
        $null = $capture.Handle
    } finally {
        $env:LOCALAPPDATA = $savedLocalAppData
    }

    if (!$capture.WaitForExit(90000)) {
        $capture.Kill(); $capture.WaitForExit(); throw "Capture timed out: $view"
    }
    $capture.WaitForExit()
    if ($capture.ExitCode -ne 0) { throw "Capture failed: $view ($($capture.ExitCode))" }

    $png = Join-Path $directory 'asset_utilities_6_noon.png'
    if (!(Test-Path -LiteralPath $png)) {
        # Check for alternative png names if any
        $foundPng = Get-ChildItem -Path $directory -Filter "*.png" | Select-Object -First 1
        if ($foundPng) {
            $png = $foundPng.FullName
        } else {
            throw "PNG missing in $($directory): $($view)"
        }
    }

    $manifest = Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt') -Raw
    if ($manifest -notmatch 'document_name=Colonnade Wave Villa') {
        throw "Wrong specimen captured in $($view): expected Colonnade Wave Villa"
    }

    $targetFile = Join-Path (Split-Path $directory -Parent) "$view.png"
    Copy-Item -LiteralPath $png -Destination $targetFile -Force
    if (Test-Path -LiteralPath $artifactsDir) {
        Copy-Item -LiteralPath $png -Destination (Join-Path $artifactsDir "colonnade-wave-villa-dx12-$view.png") -Force
    }
    Write-Output "OK DX12 $view -> $targetFile"
}
Write-Output "All DX12 captures completed for Colonnade Wave Villa."
