param(
    [string]$Output = 'out/visual-reviews/estate-refinement/dx12',
    [ValidateSet(3,4)][int[]]$Slots = @(3,4),
    [ValidateSet('front','three-quarter','rear','left','right','roof','street','night')][string[]]$Views = @('front','three-quarter','rear','left','right','roof','street','night')
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
$captures = @()
foreach ($slot in $Slots) {
    foreach ($view in $Views) {
        $directory = [IO.Path]::GetFullPath((Join-Path $repo "$Output/house-$slot-$view"))
        $profile = Join-Path $directory 'profile'
        New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
        $captureArgs = @("--asset-utility-capture=`"$directory`"", '--quality-kind=growable',
            "--quality-index=$slot", '--quality-audit-fit', "--time-of-day=$(if ($view -eq 'night') {21} else {12})")
        if ($view -eq 'rear') { $captureArgs += '--quality-rear' }
        if ($view -eq 'street') { $captureArgs += '--quality-house-eye' }
        if ($view -in @('front','left','right','roof')) { $captureArgs += "--quality-estate-view=$view" }
        $savedLocalAppData = $env:LOCALAPPDATA
        try {
            $env:LOCALAPPDATA = $profile
            $process = Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
                -RedirectStandardError (Join-Path $directory 'stderr.log')
            $null = $process.Handle
        } finally { $env:LOCALAPPDATA = $savedLocalAppData }
        if (!$process.WaitForExit(60000)) {
            $process.Kill(); $process.WaitForExit(); throw "Capture timeout for house $slot / $view"
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Capture failed for house $slot / $view ($($process.ExitCode))" }
        $manifestPath = Join-Path $directory 'asset_utility_capture.txt'
        $manifest = Get-Content -LiteralPath $manifestPath -Raw
        $name = if ($slot -eq 3) {'Modern Eaves Court Villa'} else {'Yamate Tile Gate Estate'}
        if ($manifest -notmatch "document_name=$([regex]::Escape($name))") { throw "Wrong specimen: $manifestPath" }
        $filename = [regex]::Match($manifest,'(?m)^file=(.+)$').Groups[1].Value.Trim()
        if (!$filename.EndsWith('.png')) { throw "Expected PNG capture: $filename" }
        $source = Join-Path $directory $filename
        $target = Join-Path (Split-Path $directory -Parent) "house-$slot-$view.png"
        Copy-Item -LiteralPath $source -Destination $target -Force
        $captures += @{slot=$slot;view=$view;file=$target;sha256=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash}
        Write-Output "Captured DX12 house $slot / $view -> $target"
    }
}
@{build='web-ui-release';executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;captures=$captures} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $repo "$Output/manifest.json") -Encoding utf8
