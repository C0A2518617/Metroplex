param([Parameter(Mandatory=$true)][string]$OutputRoot)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$exe=Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$destination=[IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if(Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory' }
New-Item -ItemType Directory -Path $destination | Out-Null
foreach($case in @(@{name='mixed-overview';index=2;close=$false},@{name='surface-portal';index=1;close=$true},@{name='mixed-portal';index=2;close=$true})) {
    $caseRoot=Join-Path $destination $case.name
    $profile=Join-Path $caseRoot 'profile'
    New-Item -ItemType Directory -Path (Join-Path $profile 'Metroplex') -Force | Out-Null
    $settings=Join-Path $env:LOCALAPPDATA 'Metroplex/settings.ini'
    if(Test-Path -LiteralPath $settings) { Copy-Item -LiteralPath $settings -Destination (Join-Path $profile 'Metroplex/settings.ini') }
    $arguments=@('--flat-terrain',('--asset-utility-capture="'+$caseRoot+'"'),'--quality-kind=rail-grade',('--quality-index='+$case.index),'--time-of-day=12')
    if($case.close) { $arguments+='--quality-close' }
    $manifest=[ordered]@{executable=$exe;sha256=(Get-FileHash $exe).Hash;arguments=$arguments;status='starting'}
    $manifestPath=Join-Path $caseRoot 'manifest.json'
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
    $savedProfile=$env:LOCALAPPDATA; $process=$null
    try {
        try {
            $env:LOCALAPPDATA=$profile
            $process=Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo -WindowStyle Hidden -PassThru -RedirectStandardOutput "$caseRoot/stdout.log" -RedirectStandardError "$caseRoot/stderr.log"
        } finally { $env:LOCALAPPDATA=$savedProfile }
        $null=$process.Handle
        $manifest.pid=$process.Id
        $timer=[Diagnostics.Stopwatch]::StartNew()
        while(!$process.WaitForExit(10000)) {
            Write-Output "$($case.name): $([int]$timer.Elapsed.TotalSeconds)s"
            if($timer.Elapsed.TotalSeconds -gt 180) { throw 'Owned rail capture timed out' }
        }
        $process.WaitForExit()
        if($process.ExitCode -ne 0) { throw "Rail capture exited $($process.ExitCode)" }
        if(!(Test-Path -LiteralPath (Join-Path $caseRoot 'asset_utilities_6_noon.bmp'))) { throw 'Rail image missing' }
        if(!(Test-Path -LiteralPath (Join-Path $caseRoot 'asset_utility_capture.txt'))) { throw 'Rail metadata missing' }
        $manifest.status='complete'
        Write-Output "$($case.name): complete"
    } catch {
        $manifest.status='failed';$manifest.error=$_.Exception.Message
        throw
    } finally {
        $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $manifestPath
        if($process) { if(!$process.HasExited) { $process.Kill();$process.WaitForExit(10000) | Out-Null };$process.Dispose() }
    }
}
