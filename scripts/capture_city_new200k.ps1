param(
    [string]$OutputDirectory = '',
    [string]$RecipePath = '',
    [switch]$Evaluate,
    [switch]$SkipBuild,
    [switch]$PlanOnly
)
$ErrorActionPreference = 'Stop'
Import-Module Microsoft.PowerShell.Utility -ErrorAction Stop
$root = Split-Path $PSScriptRoot -Parent
$reviewRoot = [IO.Path]::GetFullPath((Join-Path $root 'out/visual_review'))
$recipePath = if ($RecipePath) { [IO.Path]::GetFullPath($RecipePath) } else {
    Join-Path $PSScriptRoot 'capture_city_new200k.recipe.json'
}
$recipe = Get-Content -Raw -Encoding utf8 -LiteralPath $recipePath | ConvertFrom-Json
if (!$OutputDirectory) {
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMddTHHmmssZ')
    $OutputDirectory = "out/visual_review/captures/new200k/$stamp-$([Guid]::NewGuid().ToString('N').Substring(0,8))"
}
$output = [IO.Path]::GetFullPath($(if ([IO.Path]::IsPathRooted($OutputDirectory)) {
    $OutputDirectory
} else { Join-Path $root $OutputDirectory }))
if (!$output.StartsWith($reviewRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be a fresh directory inside out/visual_review.'
}
$plan = [ordered]@{
    recipe=$recipe.recipe; recipe_sha256=(Get-FileHash -LiteralPath $recipePath -Algorithm SHA256).Hash
    city='new200k'; build='web-ui-release'; output=$output
    seed=$recipe.seed; prepare_frames=$recipe.prepare_frames
    width=$recipe.width; height=$recipe.height; evaluate=[bool]$Evaluate
    vertical_fov_degrees=$recipe.vertical_fov_degrees
    camera_coordinates=$recipe.camera_coordinates
    expected_images=$recipe.shots.Count; shots=$recipe.shots; look=$recipe.look
}
if ($PlanOnly) { $plan | ConvertTo-Json -Depth 10; exit 0 }
if (Test-Path -LiteralPath $output) { throw 'OutputDirectory already exists; use a fresh directory.' }
Push-Location $root
try {
    if (!$SkipBuild) {
        & (Join-Path $root 'build.bat') build
        if ($LASTEXITCODE -ne 0) { throw "web-ui-release build failed: $LASTEXITCODE" }
    }
    $exe = Join-Path $root 'build/web-ui-release/bin/metroplex.exe'
    if (!(Test-Path -LiteralPath $exe)) { throw 'Missing web-ui-release executable.' }
    $exeHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
    New-Item -ItemType Directory -Path $output | Out-Null
    Copy-Item -LiteralPath $recipePath -Destination (Join-Path $output 'recipe.json')
    $plan | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'plan.json')
    Add-Type -AssemblyName System.Drawing
    $jpegCodec = [Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'
    $jpegParameters = New-Object Drawing.Imaging.EncoderParameters(1)
    $jpegParameters.Param[0] = New-Object Drawing.Imaging.EncoderParameter([Drawing.Imaging.Encoder]::Quality, [long]92)
    $captures = @()
    $directory = Join-Path $output '_details'
    New-Item -ItemType Directory -Path $directory | Out-Null
    $sequencePath = Join-Path $directory 'camera-sequence.tsv'
    $lightingPath=Join-Path $directory 'camera-lighting.tsv'
    $lighting=@($recipe.shots | ForEach-Object {
        ([double]$_.hour).ToString('G17',[Globalization.CultureInfo]::InvariantCulture)+"`t"+$(if($_.photo_dof){'1'}else{'0'})
    })
    [IO.File]::WriteAllLines($lightingPath,[string[]]$lighting,(New-Object Text.UTF8Encoding($false)))
    $sequence = @($recipe.shots | ForEach-Object {
        $values = @($_.camera.x, $_.camera.y, $_.camera.z, $_.camera.view_height,
            ([double]$_.camera.yaw_degrees * [Math]::PI / 180.0),
            ([double]$_.camera.pitch_degrees * [Math]::PI / 180.0),
            ([double]$recipe.vertical_fov_degrees * [Math]::PI / 180.0))
        $fields = @($values | ForEach-Object { ([double]$_).ToString('G17', [Globalization.CultureInfo]::InvariantCulture) })
        ($fields -join "`t") + "`t" + (Join-Path $output ($_.id + '.png'))
    })
    [IO.File]::WriteAllLines($sequencePath, [string[]]$sequence, (New-Object Text.UTF8Encoding($false)))
    $profile = Join-Path $directory 'profile'
    # Optional root-level "look" object shares the renderer's visual tuning keys.
    & python3 (Join-Path $root 'scripts/capture_look.py') $recipePath --profile $profile
    if ($LASTEXITCODE -ne 0) { throw 'Invalid capture look settings.' }
    $save = Join-Path $directory 'city200k.city'
    $hourText = ([double]$recipe.shots[0].hour).ToString('G17', [Globalization.CultureInfo]::InvariantCulture)
    $arguments = @('--play-city=new200k','--flat-terrain',"--seed=$($recipe.seed)",
        "--time-of-day=$hourText",'--play-city-capture-view=street',
        "--play-city-capture-frame=$($recipe.prepare_frames)",
        ('--play-city-capture="' + (Join-Path $output ($recipe.shots[0].id + '.png')) + '"'),
        ('--play-city-capture-sequence="' + $sequencePath + '"'),
        ('--play-city-capture-lighting="' + $lightingPath + '"'),
        ('--play-city-save="' + $save + '"'))
    $previousLocal = $env:LOCALAPPDATA
    $started = Get-Date
    Write-Output "[New200K] Loading city once for $($recipe.shots.Count) camera positions..."
    try {
        $env:LOCALAPPDATA = $profile
        $process = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $root `
            -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $directory 'stdout.log') `
            -RedirectStandardError (Join-Path $directory 'stderr.log')
    } finally { $env:LOCALAPPDATA = $previousLocal }
    $null = $process.Handle
    $reported = 0
    while (!$process.WaitForExit(1000)) {
        $completed = @(Get-ChildItem -LiteralPath $output -Filter '*.png' -File).Count
        if ($completed -ne $reported) {
            Write-Output "[New200K] Captured $completed/$($recipe.shots.Count) images."
            $reported = $completed
        }
        if (((Get-Date) - $started).TotalSeconds -gt 600) {
            $process.Kill()
            throw "Capture sequence timed out. Logs and completed images remain at $output"
        }
    }
    $process.WaitForExit()
    if ($process.ExitCode -ne 0) { throw "Capture sequence failed: $($process.ExitCode). See $directory/stderr.log" }
    $gameLog = Join-Path $directory 'metroplex.log'
    Copy-Item -LiteralPath (Join-Path $profile 'Metroplex/logs/metroplex.log') -Destination $gameLog
    $cameraLogs = @(Get-Content -LiteralPath $gameLog |
        Select-String 'Capture camera: x=(\S+) y=(\S+) z=(\S+) yaw=(\S+) pitch=(\S+) fov=(\S+)')
    if ($cameraLogs.Count -ne $recipe.shots.Count) { throw 'Incomplete capture camera log; rebuild web-ui-release.' }
    if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $exeHash) {
        throw 'Executable changed during capture; restart with one consistent build.'
    }
    $inspection = Join-Path $directory 'save-inspection.txt'
    & (Join-Path $root 'build/web-ui-release/bin/metroplex_shipping_probe.exe') inspect-city $save 2>&1 |
        Set-Content -LiteralPath $inspection -Encoding utf8
    if ($LASTEXITCODE -ne 0) { throw 'Saved city inspection failed.' }
    $shaderHashes = [ordered]@{}
    Get-ChildItem -LiteralPath (Join-Path (Split-Path $exe) 'shaders') -Filter '*.cso' | Sort-Object Name |
        ForEach-Object { $shaderHashes[$_.Name] = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
    $plan['shader_sha256'] = $shaderHashes
    $plan['elapsed_seconds'] = [Math]::Round(((Get-Date) - $started).TotalSeconds, 3)
    $plan['camera_settle_frames'] = 4
    $plan['save'] = $save
    $plan['save_inspection'] = $inspection
    $plan['capture_arguments'] = $arguments
    $shotIndex = 0
    foreach ($shot in $recipe.shots) {
        $cameraValues = [ordered]@{
            'eye-x'=$shot.camera.x; 'eye-y'=$shot.camera.y; 'eye-z'=$shot.camera.z
            height=$shot.camera.view_height
            yaw=([double]$shot.camera.yaw_degrees * [Math]::PI / 180.0)
            pitch=([double]$shot.camera.pitch_degrees * [Math]::PI / 180.0)
            fov=([double]$recipe.vertical_fov_degrees * [Math]::PI / 180.0)
        }
        $cameraLog = $cameraLogs[$shotIndex++]
        $actualCamera = [ordered]@{}
        $axisNames = @('x','y','z','yaw','pitch','fov')
        for ($axis = 0; $axis -lt $axisNames.Count; ++$axis) {
            $actualCamera[$axisNames[$axis]] = [double]::Parse($cameraLog.Matches[0].Groups[$axis + 1].Value,
                [Globalization.CultureInfo]::InvariantCulture)
        }
        foreach ($axis in @('x','y','z')) {
            if ([Math]::Abs($actualCamera[$axis] - [double]$shot.camera.$axis) -gt 0.000001) {
                throw "Camera eye mismatch for $($shot.id), axis $axis."
            }
        }
        foreach ($axis in @('yaw','pitch','fov')) {
            $difference = $actualCamera[$axis] - $cameraValues[$axis]
            if ($axis -eq 'yaw') { $difference = [Math]::IEEERemainder($difference, 2.0 * [Math]::PI) }
            if ([Math]::Abs($difference) -gt 0.000001) {
                throw "Camera angle mismatch for $($shot.id), axis $axis."
            }
        }
        $png = Join-Path $output ($shot.id + '.png')
        $jpg = Join-Path $output ($shot.id + '.jpg')
        $sourceImage = [Drawing.Image]::FromFile($png)
        try {
            if ($sourceImage.Width -ne $recipe.width -or $sourceImage.Height -ne $recipe.height) {
                throw "Unexpected capture resolution: $($sourceImage.Width)x$($sourceImage.Height)"
            }
            $sourceImage.Save($jpg, $jpegCodec, $jpegParameters)
        } finally { $sourceImage.Dispose() }
        $captures += [ordered]@{
            id=$shot.id; group=$shot.group; hour=$shot.hour; photo_dof=[bool]$shot.photo_dof; camera=$shot.camera; actual_camera=$actualCamera
            source_image=$shot.source_image
            png=$png; png_sha256=(Get-FileHash -LiteralPath $png -Algorithm SHA256).Hash
            review_jpg=$jpg; review_jpg_sha256=(Get-FileHash -LiteralPath $jpg -Algorithm SHA256).Hash
            details=$gameLog
        }
    }
    $jpegParameters.Dispose()
    $plan['executable_sha256'] = $exeHash
    $plan['captures'] = $captures
    $plan['created_utc'] = [DateTime]::UtcNow.ToString('o')
    $plan | ConvertTo-Json -Depth 12 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'capture-manifest.json')

    $gallery = @('<!doctype html><html lang="ja"><meta charset="utf-8"><title>New200K quality captures</title>',
        '<style>body{background:#181c24;color:#eee;font:16px sans-serif;margin:24px}img{max-width:100%;height:auto}figure{margin:24px 0}a{color:#9dcfff}</style>',
        '<h1>New200K quality captures</h1><p>Fixed seed 200000. PNG originals. <a href="capture-manifest.json">Capture manifest</a></p>')
    foreach ($shot in $recipe.shots) {
        $caption = [Net.WebUtility]::HtmlEncode("$($shot.id) | hour=$($shot.hour) | camera=$($shot.camera | ConvertTo-Json -Compress)")
        $gallery += "<figure><figcaption>$caption</figcaption><a href='$($shot.id).png'><img loading='lazy' src='$($shot.id).jpg' alt='$($shot.id)'></a></figure>"
    }
    $gallery += '</html>'
    $gallery | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'index.html')
    Write-Output "[New200K] Saved $($captures.Count) captures: $output"
    if ($Evaluate) {
        $reviews = @()
        foreach ($group in @($recipe.shots | ForEach-Object group | Select-Object -Unique)) {
            $images = @($captures | Where-Object group -eq $group | ForEach-Object { $_.review_jpg })
            $contextPath = Join-Path $output ("context-$group.txt")
            @($recipe.context, "Review group: $group. Camera XYZ is the eye position in metres; yaw_degrees/pitch_degrees are degrees, pitch measured from vertical.",
                ($recipe.shots | Where-Object group -eq $group | ConvertTo-Json -Depth 6)) |
                Set-Content -Encoding utf8 -LiteralPath $contextPath
            $resultPath = Join-Path $output ("review-$group.json")
            $reviewArguments = @('-i') + $images + @('-t','general','--context-file',$contextPath,'--output',$resultPath)
            Write-Output "[New200K] Reviewing $group ($($images.Count) images)..."
            & (Join-Path $root 'tools/visual_review/check.bat') @reviewArguments
            if ($LASTEXITCODE -ne 0) { throw "Review failed: $group, exit=$LASTEXITCODE. Captures remain at $output" }
            $result = Get-Content -Raw -Encoding utf8 -LiteralPath $resultPath | ConvertFrom-Json
            $reviews += [ordered]@{ group=$group; result=$resultPath; verdict=$result.review.verdict; review=$result.review }
        }
        $verdict = 'pass'
        if (@($reviews | Where-Object verdict -eq 'needs_attention').Count) { $verdict = 'needs_attention' }
        elseif (@($reviews | Where-Object verdict -ne 'pass').Count) { $verdict = 'inconclusive' }
        @{ advisory=$true; verdict=$verdict; recipe=$recipe.recipe; reviews=$reviews } |
            ConvertTo-Json -Depth 16 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'evaluation.json')
        $summary = @('# New200K visual review', '', "Overall: **$verdict** (advisory)", '',
            'A successful command means capture/review completed. It does not mean visual quality passed.', '')
        foreach ($review in $reviews) {
            $summary += @("## $($review.group): $($review.verdict)", '', $review.review.summary, '')
            $groupCaptures = @($captures | Where-Object group -eq $review.group)
            for ($index = 0; $index -lt $groupCaptures.Count; ++$index) {
                $imageId = $index + 1
                $shotId = $groupCaptures[$index].id
                $summary += "- image_${imageId}: [$shotId]($shotId.png)"
            }
            $summary += ''
            foreach ($finding in $review.review.findings) {
                $summary += "- [$($finding.visual_salience)] $($finding.location): $($finding.observation) (images: $($finding.image_ids -join ', '))"
            }
            $summary += @('', "Details: [review-$($review.group).json](review-$($review.group).json)", '')
        }
        $summary | Set-Content -Encoding utf8 -LiteralPath (Join-Path $output 'evaluation.md')
        Write-Output "[New200K] Advisory verdict: $verdict. See $output/evaluation.md"
    }
} finally { Pop-Location }
