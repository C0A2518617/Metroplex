param(
    [string]$Output = 'out/visual-reviews/industrial-rebuilds/dx12',
    [ValidateSet(15,16,17,18,19,20,21,84,85,86,87,88,89,90)][int[]]$Slots = @(15,16,17,18,19,20,21,84,85,86,87,88,89,90),
    [ValidateSet('front','three-quarter','rear','left','right','roof','street','night')][string[]]$Views = @('front','three-quarter','rear','left','right','roof','street','night'),
    [ValidateRange(1,4)][int]$Workers = 3
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
if ($Workers -gt 1) {
    $jobs = @()
    for ($worker=0; $worker -lt [Math]::Min($Workers,$Slots.Count); $worker++) {
        $group = @(); for ($i=$worker; $i -lt $Slots.Count; $i+=$Workers) { $group += $Slots[$i] }
        $configuration = [pscustomobject]@{Script=$PSCommandPath;Output="$Output/worker-$worker";Slots=$group;Views=$Views}
        $jobs += Start-Job -ArgumentList $configuration -ScriptBlock {
            param($configuration)
            & $configuration.Script -Output $configuration.Output -Slots $configuration.Slots -Views $configuration.Views -Workers 1
        }
    }
    $jobs | Wait-Job | Out-Null
    $jobs | Receive-Job -ErrorAction Stop
    if (@($jobs | Where-Object State -ne 'Completed').Count) { throw 'Native capture worker failed.' }
    $captures = @(); $binaryHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    for ($worker=0; $worker -lt $jobs.Count; $worker++) {
        $manifest = Get-Content -LiteralPath (Join-Path $repo "$Output/worker-$worker/manifest.json") -Raw | ConvertFrom-Json
        if ($manifest.executable_sha256 -ne $binaryHash) { throw 'Capture workers used different executable versions.' }
        foreach ($capture in $manifest.captures) {
            $target = [IO.Path]::GetFullPath((Join-Path $repo "$Output/factory-$($capture.slot)-$($capture.view).png"))
            Copy-Item -LiteralPath $capture.file -Destination $target -Force
            if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $capture.sha256) { throw 'Capture copy changed pixels.' }
            $capture.file = $target; $captures += $capture
        }
    }
    if ($captures.Count -ne $Slots.Count*$Views.Count) { throw 'Incomplete native capture set.' }
    @{build='web-ui-release';executable_sha256=$binaryHash;captures=$captures} |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $repo "$Output/manifest.json") -Encoding utf8
    $jobs | Remove-Job
    Write-Output "Captured $($captures.Count) native images with $Workers isolated workers."
    exit
}
$captures = @()
foreach ($slot in $Slots) {
    foreach ($view in $Views) {
        $directory = [IO.Path]::GetFullPath((Join-Path $repo "$Output/factory-$slot-$view"))
        $profile = Join-Path $directory 'profile'
        New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
        $captureArgs = @("--asset-utility-capture=`"$directory`"", '--quality-kind=growable',
            "--quality-index=$slot", '--quality-audit-fit', '--quality-appearance=original', "--time-of-day=$(if ($view -eq 'night') {21} else {12})")
        if ($view -eq 'street') { $captureArgs += '--quality-house-eye' }
        if ($view -in @('front','rear','left','right','roof')) { $captureArgs += "--quality-estate-view=$view" }
        $savedLocalAppData = $env:LOCALAPPDATA
        try {
            $env:LOCALAPPDATA = $profile
            $process = Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
                -RedirectStandardError (Join-Path $directory 'stderr.log')
            $null = $process.Handle
        } finally { $env:LOCALAPPDATA = $savedLocalAppData }
        if (!$process.WaitForExit(60000)) {
            $process.Kill(); $process.WaitForExit(); throw "Capture timeout for factory $slot / $view"
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Capture failed for factory $slot / $view ($($process.ExitCode))" }
        $manifestPath = Join-Path $directory 'asset_utility_capture.txt'
        $manifest = Get-Content -LiteralPath $manifestPath -Raw
        $name = @{15='Repair Workshop';16='Light Fabrication';17='Local Warehouse';18='Assembly Works';19='Freight Processing';20='Metro Foundry';21='Automated Plant';84='Sawtooth Textile Works';85='Prepared Food Factory';86='Refrigerated Distribution Depot';87='Timber Processing Yard';88='Urban Printing Works';89='Coatings Chemical Works';90='Metal Recovery Works'}[$slot]
        if ($manifest -notmatch "document_name=$([regex]::Escape($name))") { throw "Wrong specimen: $manifestPath" }
        $filename = [regex]::Match($manifest,'(?m)^file=(.+)$').Groups[1].Value.Trim()
        if (!$filename.EndsWith('.png')) { throw "Expected PNG capture: $filename" }
        $source = Join-Path $directory $filename
        $target = Join-Path (Split-Path $directory -Parent) "factory-$slot-$view.png"
        Copy-Item -LiteralPath $source -Destination $target -Force
        $captures += @{slot=$slot;view=$view;file=$target;sha256=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash}
        Write-Output "Captured DX12 factory $slot / $view -> $target"
    }
}
@{build='web-ui-release';executable_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash;captures=$captures} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $repo "$Output/manifest.json") -Encoding utf8
