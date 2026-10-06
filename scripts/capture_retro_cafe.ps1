param(
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [ValidateSet('hero','front','rear','street','night','night-street','distance','eye','night-eye')]
    [string[]]$Views = @('hero','front','street','rear','night','distance'),
    [string]$Appearance = '',
    [ValidateRange(0,23.999)][double]$NightHour = 21,
    [ValidateRange(0,23.999)][double]$DayHour = 12
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$output = [IO.Path]::GetFullPath((Join-Path $repo $OutputRoot))
if (Test-Path -LiteralPath $output) { throw "Choose a new output directory: $output" }
New-Item -ItemType Directory -Path $output | Out-Null
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build web-ui-release first.' }
Add-Type -AssemblyName System.Drawing
$models = @(@{Index=9; Name='Neighborhood Cafe'; Slug='retro-cafe'})
$manifest = [ordered]@{
    exe=$exe; exe_sha256=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    appearance=$Appearance; captures=@()
    inputs=@(Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/shaders') -File |
        ForEach-Object { @{path=$_.FullName; sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} })
}
$manifest.inputs += @('textures.manifest','sign_cafe_komorebi.png','cafe_refine_walnut_v01.png','cafe_refine_floor_v01.png' |
    ForEach-Object {
        $path=Join-Path $repo ('build/web-ui-release/bin/assets/textures/buildings/'+$_)
        @{path=$path; sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}
    })
$manifest.inputs += @(Get-ChildItem -LiteralPath (Join-Path $repo 'build/web-ui-release/bin/assets/textures/buildings') -Filter '*smallshop_02.png' |
    ForEach-Object { @{path=$_.FullName; sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash} })
foreach ($model in $models) {
    foreach ($view in $Views) {
        $directory = Join-Path $output ($model.Slug + '-' + $view)
        $profile = Join-Path $directory 'profile'
        New-Item -ItemType Directory -Path $profile -Force | Out-Null
        $hour = if ($view.StartsWith('night')) {$NightHour} else {$DayHour}
        $arguments = @('--asset-utility-capture="'+$directory+'"', '--quality-kind=growable',
            "--quality-index=$($model.Index)", '--quality-audit-fit', ('--time-of-day='+$hour.ToString([Globalization.CultureInfo]::InvariantCulture)))
        if ($view -eq 'rear') { $arguments += '--quality-rear' }
        if ($view.EndsWith('eye')) { $arguments += '--quality-shop-eye' }
        if ($Appearance) { $arguments += "--quality-appearance=$Appearance" }
        $height=8.6; $pitch=1.08; $target=1.9; $yaw=-.55
        if ($view -eq 'front') { $pitch=1.40; $yaw=0; $height=7.0 }
        if ($view -in @('street','night-street')) { $height=5.7; $pitch=1.40; $target=1.35; $yaw=-.32 }
        if ($view.EndsWith('eye')) { $height=4.8; $pitch=1.55; $target=1.55; $yaw=-.32 }
        if ($view -eq 'rear') { $yaw=3.69 }
        if ($view -eq 'distance') { $height=20.0; $pitch=1.08 }
        $arguments += @('--perf-ui-soak', '--perf-fixed-ui', '--perf-still-camera',
            '--perf-paused', '--perf-width=1920', '--perf-height=1080',
            "--perf-camera-height=$height", "--perf-camera-pitch=$pitch",
            "--perf-camera-yaw=$yaw", "--perf-camera-target-height=$target",
            ('--perf-profile="'+$profile+'"'), ('--perf-capture="'+$directory+'/perf.txt"'))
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
