param(
    [string]$Stage = 'final',
    [ValidateRange(0,23.999)][double]$Hour = 12,
    [ValidateSet('front-roof','rear-roof','front-eye','rear-eye','front-detail','rear-detail','rear-equipment')]
    [string[]]$Views = @('front-roof','rear-roof','front-eye','rear-eye','front-detail','rear-detail','rear-equipment'),
    [switch]$SkipBuild,
    [switch]$DetailsOnly
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
if ($Stage -notmatch '^[a-zA-Z0-9_-]+$') { throw 'Stage must be a simple folder name.' }
if (!$SkipBuild) {
    & (Join-Path $repo 'build.bat') build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed.' }
}
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$output = Join-Path $repo "out/visual_review/house_refine/$Stage"
if ($DetailsOnly) { $Views = @('front-detail','rear-detail','rear-equipment') }
foreach ($view in $views) {
    $directory = Join-Path $output $view
    $profile = Join-Path $directory 'profile'
    New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
    $arguments = @("--asset-utility-capture=`"$directory`"",'--quality-kind=growable',
        '--quality-index=44',("--time-of-day=" + $Hour.ToString([Globalization.CultureInfo]::InvariantCulture)),'--quality-audit-fit')
    if ($view.StartsWith('rear')) { $arguments += '--quality-rear' }
    if ($view.EndsWith('eye')) { $arguments += '--quality-house-eye' }
    if ($view.EndsWith('detail')) { $arguments += '--quality-close' }
    if ($view.EndsWith('equipment')) { $arguments += '--quality-house-equipment' }
    $savedLocalAppData = $env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA = $profile
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
            -RedirectStandardError (Join-Path $directory 'stderr.log')
    } finally { $env:LOCALAPPDATA = $savedLocalAppData }
    if (!$process.WaitForExit(90000)) {
        $process.Kill(); $process.WaitForExit(); throw "Reference house capture timed out: $view"
    }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "Capture failed: $view ($($process.ExitCode))" }
    $png = Join-Path $directory 'asset_utilities_6_noon.png'
    if (!(Test-Path -LiteralPath $png)) { throw "PNG missing: $view" }
    $manifest = Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt') -Raw
    if ($manifest -notmatch 'document_name=Two Tone Townhouse') { throw 'Wrong specimen captured.' }
    Copy-Item -LiteralPath $png -Destination (Join-Path $output "$view.png") -Force
    Write-Output "OK $view"
}
Write-Output "Reference house captures: $output"
