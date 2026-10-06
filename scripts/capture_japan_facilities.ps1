param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('hero','overview','rear','street','night','street-night','campaign')]
    [string[]]$Views = @('hero','overview','rear','street','night','street-night'),
    [string]$Appearance = '',
    [Alias('Model')][ValidateSet('all','office','commercial')][string]$ModelSelection = 'all'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if (Test-Path -LiteralPath $output) { throw "Choose a new output directory: $output" }
New-Item -ItemType Directory -Path $output | Out-Null
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
Add-Type -AssemblyName System.Drawing
$models = @(
    @{Index=28; Name='Metroplex Tower'; Slug='metroplex-tower'},
    @{Index=33; Name='Civic Market Tower'; Slug='civic-market-tower'}
)
if ($ModelSelection -ne 'all') {
    $selectedIndex = if ($ModelSelection -eq 'office') {28} else {33}
    $models = @($models | Where-Object { $_.Index -eq $selectedIndex })
}
$manifest = [ordered]@{
    exe=$exe; exe_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    appearance=$Appearance; captures=@()
    inputs=@(Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/shaders') -File |
        ForEach-Object { @{path=$_.FullName; sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} })
}
$manifest.inputs += @('textures.manifest','sign_metroplex_tower.png','sign_civic_market.png' |
    ForEach-Object {
        $path=Join-Path $repo ('build/web-ui-release/bin/assets/textures/buildings/'+$_)
        @{path=$path; sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}
    })
$manifest.inputs += @(Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/assets/textures/buildings') -Filter 'sign_campaign_*.png' |
    ForEach-Object { @{path=$_.FullName; sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} })
foreach ($model in $models) {
    foreach ($view in $Views) {
        $directory = Join-Path $output ($model.Slug + '-' + $view)
        $profile = Join-Path $directory 'profile'
        New-Item -ItemType Directory -Path $profile -Force | Out-Null
        $hour = if ($view -like '*night') {22} else {12}
        $arguments = @('--asset-utility-capture="'+$directory+'"', '--quality-kind=growable',
            "--quality-index=$($model.Index)", '--quality-audit-fit', "--time-of-day=$hour")
        if ($view -eq 'rear') { $arguments += '--quality-rear' }
        if ($Appearance) { $arguments += "--quality-appearance=$Appearance" }
        if ($view -like 'street*' -or $view -eq 'hero' -or $view -eq 'campaign') {
            # The existing isolated perf camera override runs after the asset
            # framing pass. The asset capture still finishes at its own frame.
            $height=25; $pitch=1.38; $target=7
            if ($view -eq 'hero') {
                $height=if ($model.Index -eq 28) {90} else {85}
                $pitch=1.12
                $target=if ($model.Index -eq 28) {37} else {28}
            }
            if ($view -eq 'campaign') {
                $height=43; $pitch=1.32; $target=13
            }
            $arguments += @('--perf-ui-soak', '--perf-fixed-ui', '--perf-still-camera',
                '--perf-paused', '--perf-width=1920', '--perf-height=1080',
                "--perf-camera-height=$height", "--perf-camera-pitch=$pitch",
                '--perf-camera-yaw=0.55', "--perf-camera-target-height=$target",
                ('--perf-profile="'+$profile+'"'), ('--perf-capture="'+$directory+'/perf.txt"'))
        }
        $previous = $env:LOCALAPPDATA
        try {
            $env:LOCALAPPDATA = $profile
            $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $repo `
                -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
                -RedirectStandardError (Join-Path $directory 'stderr.log')
        } finally { $env:LOCALAPPDATA = $previous }
        $started = Get-Date
        while (!$process.WaitForExit(10000)) {
            if (((Get-Date)-$started).TotalSeconds -gt 180) {
                $process.Kill(); $process.WaitForExit()
                throw "Facility capture timed out: $($model.Name) $view"
            }
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "Facility capture failed: $($model.Name) $view, exit $($process.ExitCode)" }
        $runtime = Get-Content -LiteralPath (Join-Path $directory 'asset_utility_capture.txt')
        if ("document_name=$($model.Name)" -cnotin $runtime) { throw 'Runtime model name mismatch' }
        $captureImage = Get-ChildItem -LiteralPath $directory -File |
            Where-Object { $_.Extension -in @('.png','.bmp') } |
            Sort-Object @{Expression={if($_.Extension -eq '.png'){0}else{1}}} |
            Select-Object -First 1
        if (!$captureImage) { throw "No GPU image for $($model.Name) $view" }
        $png = Join-Path $output ($model.Slug + '-' + $view + '.png')
        $bitmap = [Drawing.Image]::FromFile($captureImage.FullName)
        try {
            $width=$bitmap.Width; $height=$bitmap.Height
            $bitmap.Save($png,[Drawing.Imaging.ImageFormat]::Png)
        } finally { $bitmap.Dispose() }
        $manifest.captures += @{model=$model.Name; index=$model.Index; view=$view; hour=$hour
            image=$png; width=$width; height=$height; arguments=$arguments
            sha256=(Get-FileHash -LiteralPath $png -Algorithm SHA256).Hash}
        $manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $output 'manifest.json') -Encoding utf8
        Write-Output "OK $($model.Name) $view : $png"
    }
}
