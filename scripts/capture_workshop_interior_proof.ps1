param(
    [ValidateSet('before','after')][string]$Phase='after',
    [string]$Output='out/visual-reviews/workshop-interior-proof',
    [string]$Executable='',
    [int]$BeforeRevision=2,
    [int]$AfterRevision=3,
    [string[]]$Views=@()
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
if(!$Executable) {
    $Executable=if($Phase -eq 'before') {"$Output/baseline/metroplex.exe"} else {'build/web-ui-release/bin/metroplex.exe'}
}
$exe=[IO.Path]::GetFullPath((Join-Path $repo $Executable))
if(!(Test-Path -LiteralPath $exe)) {throw "Missing web-ui-release specimen binary: $exe"}
$binaryHash=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
$shaderRoot=Join-Path (Split-Path $exe -Parent) 'shaders'
$shaders=@{}
foreach($file in Get-ChildItem -LiteralPath $shaderRoot -Filter '*.cso') {
    $shaders[$file.Name]=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
}
$captureViews=@(
    @{name='three-quarter-day';hour=12;camera='three-quarter'},
    @{name='three-quarter-night';hour=21;camera='three-quarter'},
    @{name='front-day';hour=12;camera='front'},
    @{name='front-night';hour=21;camera='front'},
    @{name='street-day';hour=12;camera='street'},
    @{name='street-night';hour=21;camera='street'},
    @{name='rear-day';hour=12;camera='rear'},
    @{name='three-quarter-closed';hour=2;camera='three-quarter'},
    @{name='left-day';hour=12;camera='left'},
    @{name='right-day';hour=12;camera='right'},
    @{name='roof-day';hour=12;camera='roof'},
    @{name='rear-night';hour=21;camera='rear'}
)
if($Views.Count) {
    foreach($requested in $Views) {if($requested -notin $captureViews.name) {throw "Unknown capture view: $requested"}}
    $captureViews=@($captureViews | Where-Object {$_.name -in $Views})
} elseif($BeforeRevision -eq 2 -and $AfterRevision -eq 3) {
    $captureViews=@($captureViews | Select-Object -First 8)
}
$captures=@()
foreach($view in $captureViews) {
    $directory=[IO.Path]::GetFullPath((Join-Path $repo "$Output/$Phase/$($view.name)"))
    $profile=Join-Path $directory 'profile'
    New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
    $captureArgs=@("--asset-utility-capture=`"$directory`"",'--quality-kind=growable',
        '--quality-index=15','--quality-audit-fit','--quality-appearance=original',"--time-of-day=$($view.hour)")
    if($view.camera -eq 'street') {$captureArgs+='--quality-house-eye'}
    if($view.camera -in @('front','rear','left','right','roof')) {$captureArgs+="--quality-estate-view=$($view.camera)"}
    $savedLocalAppData=$env:LOCALAPPDATA
    try {
        $env:LOCALAPPDATA=$profile
        $process=Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
            -RedirectStandardError (Join-Path $directory 'stderr.log')
        $null=$process.Handle
    } finally {$env:LOCALAPPDATA=$savedLocalAppData}
    if(!$process.WaitForExit(60000)) {$process.Kill();$process.WaitForExit();throw "Capture timeout $Phase / $($view.name)"}
    $process.WaitForExit()
    if($process.ExitCode -ne 0) {throw "Capture failed $Phase / $($view.name): $($process.ExitCode)"}
    $manifest=Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt') -Raw
    if($manifest -notmatch '(?m)^document_name=Repair Workshop\r?$' -or
        $manifest -notmatch "(?m)^hour=$($view.hour)\r?`$") {throw 'Wrong building or capture hour'}
    $filename=[regex]::Match($manifest,'(?m)^file=(.+)$').Groups[1].Value.Trim()
    if(!$filename.EndsWith('.png')) {throw 'PNG expected'}
    $target=Join-Path (Split-Path $directory -Parent) "$($view.name).png"
    Copy-Item -LiteralPath (Join-Path $directory $filename) -Destination $target -Force
    $captures+=@{view=$view.name;hour=$view.hour;camera=$view.camera;file=$target;
        sha256=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash;arguments=$captureArgs}
    Write-Output "Captured DX12 workshop $Phase / $($view.name)"
}
@{phase=$Phase;slot=15;revision=$(if($Phase -eq 'before'){$BeforeRevision}else{$AfterRevision});build='web-ui-release';
    executable=$exe;executable_sha256=$binaryHash;shaders=$shaders;captures=$captures} |
    ConvertTo-Json -Depth 7 | Set-Content -LiteralPath (Join-Path $repo "$Output/$Phase/capture-manifest.json") -Encoding utf8
