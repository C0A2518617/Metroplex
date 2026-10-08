param(
    [string]$Output = 'out/kawara-house/dx12',
    [ValidateSet('three-quarter','rear','eye','night')]
    [string[]]$Views = @('three-quarter','rear','eye','night')
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
foreach ($view in $Views) {
    $directory = [IO.Path]::GetFullPath((Join-Path $repo "$Output/$view"))
    $profile = Join-Path $directory 'profile'
    New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
    $captureArgs = @("--asset-utility-capture=`"$directory`"", '--quality-kind=growable',
        '--quality-index=0', '--quality-audit-fit', '--time-of-day=12')
    if ($view -eq 'rear') { $captureArgs += '--quality-rear' }
    if ($view -eq 'eye') { $captureArgs += '--quality-house-eye' }
    if ($view -eq 'night') {
        $captureArgs = $captureArgs | Where-Object { $_ -ne '--time-of-day=12' }
        $captureArgs += '--time-of-day=21'
    }
    # The default audit camera is the front 3/4 roof view. Eye is the low view.
    $savedLocalAppData = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $capture = Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
            -RedirectStandardError (Join-Path $directory 'stderr.log')
        $null = $capture.Handle # retain the exit status of a short-lived process
    } finally { $env:LOCALAPPDATA = $savedLocalAppData }
    if (!$capture.WaitForExit(90000)) {
        $capture.Kill(); $capture.WaitForExit(); throw "Capture timed out: $view"
    }
    $capture.WaitForExit()
    if ($capture.ExitCode -ne 0) { throw "Capture failed: $view ($($capture.ExitCode))" }
    $png = Join-Path $directory 'asset_utilities_6_noon.png'
    if (!(Test-Path -LiteralPath $png)) { throw "PNG missing: $view" }
    $manifest = Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt') -Raw
    if ($manifest -notmatch 'document_name=Shirakabe Kawara House') { throw 'Wrong specimen captured.' }
    Copy-Item -LiteralPath $png -Destination (Join-Path (Split-Path $directory -Parent) "$view.png") -Force
    Write-Output "OK $view"
}
