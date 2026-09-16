param(
    [Parameter(Mandatory=$true)][string]$Save,
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateRange(120,3600)][int]$WarmupFrames=600
)
$ErrorActionPreference='Stop'
$repo=Split-Path $PSScriptRoot -Parent
$source=(Resolve-Path -LiteralPath $Save).Path
$destination=[IO.Path]::GetFullPath($(if([IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot } else { Join-Path $repo $OutputRoot }))
if(Test-Path -LiteralPath $destination) { throw 'Use a fresh output directory.' }
New-Item -ItemType Directory -Path $destination | Out-Null
$sourceHash=(Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
$shell=(Get-Process -Id $PID).Path
$cases=@()
foreach($distance in @(@('close',65),@('district',250),@('far',1500))) {
    foreach($condition in @(@('day',12,'clear'),@('night',21,'clear'),@('rain',12,'rain'))) {
        $name=$distance[0]+'-'+$condition[0]
        $folder=Join-Path $destination $name
        Write-Output "Visual matrix: $name"
        # Separate shell: measure_saved_city deliberately exits its process.
        & $shell -NoProfile -File (Join-Path $PSScriptRoot 'measure_saved_city.ps1') `
            -Save $source -OutputRoot $folder -Speed 1 -Seconds 15 `
            -WarmupFrames $WarmupFrames -Paused -Cinematic -SceneCapture `
            -CameraHeight $distance[1] -Hour $condition[1] -Weather $condition[2]
        if($LASTEXITCODE -ne 0) { throw "Capture failed: $name" }
        $scene=Join-Path $folder 'result.txt.scene.bmp'
        if(!(Test-Path -LiteralPath $scene)) { throw "Missing native image: $name" }
        $cases+=@{name=$name;scene=$scene;manifest=(Join-Path $folder 'capture.json')}
    }
}
$afterHash=(Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
if($afterHash -ne $sourceHash) { throw 'Source save changed during capture.' }
@{source=$source;sha256=$sourceHash;cases=$cases;note='Nine native captures, not an automatic beauty pass. Readback timings are not play-performance measurements.'} |
    ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $destination 'matrix.json') -Encoding utf8
Write-Output 'Visual matrix complete. Inspect all nine scenes; source save unchanged.'
