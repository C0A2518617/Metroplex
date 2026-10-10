param(
    [string]$Output='out/visual-reviews/industrial-interiors/after',
    [ValidateSet('before','after')][string]$Phase='after',
    [string]$Executable='',
    [int[]]$Slots=@(16,17,18,19,20,21,84,85,86,87,88,89,90),
    [string[]]$Views=@('three-quarter-day','three-quarter-night','front-day','front-night','street-day','street-night','rear-day','left-day','right-day','roof-day','closed','evening'),
    [ValidateRange(1,3)][int]$Workers=3
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
if(!$Executable){$Executable=if($Phase -eq 'before'){'out/visual-reviews/industrial-interiors/baseline/metroplex.exe'}else{'build/web-ui-release/bin/metroplex.exe'}}
$exe=if([IO.Path]::IsPathRooted($Executable)){$Executable}else{Join-Path $repo $Executable}
if(!(Test-Path -LiteralPath $exe)){throw 'Build specimen binary is missing'}
$binaryHash=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
$shaders=@{}
foreach($file in Get-ChildItem -LiteralPath (Join-Path (Split-Path $exe -Parent) 'shaders') -Filter '*.cso') {
    $shaders[$file.Name]=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
}
$names=@{16='Light Fabrication';17='Local Warehouse';18='Assembly Works';19='Freight Processing';20='Metro Foundry';21='Automated Plant';84='Sawtooth Textile Works';85='Prepared Food Factory';86='Refrigerated Distribution Depot';87='Timber Processing Yard';88='Urban Printing Works';89='Coatings Chemical Works';90='Metal Recovery Works'}
$specs=@{
    'three-quarter-day'=@(12,'three-quarter');'three-quarter-night'=@(21,'three-quarter');
    'front-day'=@(12,'front');'front-night'=@(21,'front');'street-day'=@(12,'street');'street-night'=@(21,'street');
    'rear-day'=@(12,'rear');'left-day'=@(12,'left');'right-day'=@(12,'right');'roof-day'=@(12,'roof');'closed'=@(2,'three-quarter');'evening'=@(20,'three-quarter')
}
foreach($slot in $Slots){if(!$names.ContainsKey($slot)){throw "Unknown factory $slot"}}
foreach($view in $Views){if(!$specs.ContainsKey($view)){throw "Unknown view $view"}}
$captures=@()
New-Item -ItemType Directory -Force -Path (Join-Path $repo $Output) | Out-Null
if($Workers -gt 1) {
    $jobs=@()
    for($worker=0;$worker -lt [Math]::Min($Workers,$Slots.Count);$worker++) {
        $group=@();for($i=$worker;$i -lt $Slots.Count;$i+=$Workers){$group+=$Slots[$i]}
        $config=@{Script=$PSCommandPath;Output="$Output/worker-$worker";Phase=$Phase;Executable=$exe;Slots=$group;Views=$Views}
        $jobs+=Start-Job -ArgumentList $config -ScriptBlock {
            param($config)
            & $config.Script -Output $config.Output -Phase $config.Phase -Executable $config.Executable -Slots $config.Slots -Views $config.Views -Workers 1
        }
    }
    try {
        while(@($jobs | Where-Object State -in @('Running','NotStarted')).Count) {
            $jobs | Receive-Job
            $null=$jobs | Wait-Job -Any -Timeout 10
        }
        $jobs | Receive-Job
        if(@($jobs | Where-Object State -ne 'Completed').Count){throw 'Native capture worker failed'}
        for($worker=0;$worker -lt $jobs.Count;$worker++) {
            $data=Get-Content -LiteralPath (Join-Path $repo "$Output/worker-$worker/manifest.json") -Raw | ConvertFrom-Json
            if($data.executable_sha256 -ne $binaryHash){throw 'Capture worker used another binary'}
            $captures+=@($data.captures)
        }
    } finally {$jobs | Remove-Job -Force}
} else {
    foreach($slot in $Slots){foreach($view in $Views) {
        $hour=$specs[$view][0];$camera=$specs[$view][1]
        $directory=Join-Path $repo "$Output/factory-$slot-$view"
        $profile=Join-Path $directory 'profile'
        New-Item -ItemType Directory -Force -Path $directory,$profile | Out-Null
        $captureArgs=@("--asset-utility-capture=`"$directory`"",'--quality-kind=growable',"--quality-index=$slot",'--quality-audit-fit','--quality-appearance=original',"--time-of-day=$hour")
        if($camera -eq 'street'){$captureArgs+='--quality-house-eye'}
        if($camera -in @('front','rear','left','right','roof')){$captureArgs+="--quality-estate-view=$camera"}
        $savedLocalAppData=$env:LOCALAPPDATA
        try {
            $env:LOCALAPPDATA=$profile
            $process=Start-Process -FilePath $exe -ArgumentList $captureArgs -WorkingDirectory $repo -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') -RedirectStandardError (Join-Path $directory 'stderr.log')
            $null=$process.Handle
        } finally {$env:LOCALAPPDATA=$savedLocalAppData}
        if(!$process.WaitForExit(60000)){$process.Kill();$process.WaitForExit();throw "Capture timeout $slot / $view"}
        $process.WaitForExit()
        if($process.ExitCode -ne 0){throw "Capture failed $slot / $view ($($process.ExitCode))"}
        $manifest=Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt') -Raw
        if($manifest -notmatch "(?m)^document_name=$([regex]::Escape($names[$slot]))\r?`$" -or $manifest -notmatch "(?m)^hour=$hour\r?`$"){throw 'Wrong specimen or time'}
        $filename=[regex]::Match($manifest,'(?m)^file=(.+)$').Groups[1].Value.Trim()
        if(!$filename.EndsWith('.png')){throw 'PNG expected'}
        $target=Join-Path (Split-Path $directory -Parent) "factory-$slot-$view.png"
        Copy-Item -LiteralPath (Join-Path $directory $filename) -Destination $target -Force
        $revision=if($Phase -eq 'before'){if($slot -lt 84){2}else{1}}else{if($slot -lt 84){3}else{2}}
        $captures+=@{slot=$slot;view=$view;hour=$hour;camera=$camera;revision=$revision;file=$target;sha256=(Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash;arguments=$captureArgs}
        Write-Output "Captured DX12 factory $slot / $view ($Phase)"
    }}
}
if($captures.Count -ne $Slots.Count*$Views.Count){throw 'Incomplete capture set'}
@{phase=$Phase;build='web-ui-release';executable=$exe;executable_sha256=$binaryHash;shaders=$shaders;captures=$captures} |
    ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $repo "$Output/manifest.json") -Encoding utf8
