param(
    [string]$OutputDirectory = '',
    [switch]$Evaluate,
    [switch]$SkipBuild,
    [switch]$PlanOnly
)
$ErrorActionPreference = 'Stop'
Import-Module Microsoft.PowerShell.Utility -ErrorAction Stop
$root = Split-Path $PSScriptRoot -Parent
$reviewRoot = [IO.Path]::GetFullPath((Join-Path $root 'out/visual_review'))
$recipePath = Join-Path $PSScriptRoot 'capture_city_new200k.recipe.json'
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
    expected_images=$recipe.shots.Count; shots=$recipe.shots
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
    foreach ($shot in $recipe.shots) {
        Write-Output "[New200K] Capturing $($shot.id) at hour $($shot.hour)..."
        $directory = Join-Path $output $shot.id
        $cameraArguments = @()
        foreach ($coordinate in $shot.camera.PSObject.Properties) {
            $number = ([double]$coordinate.Value).ToString('0.########', [Globalization.CultureInfo]::InvariantCulture)
            $cameraArguments += "--capture-$($coordinate.Name)=$number"
        }
        $parameters = @{
            City='new200k'; OutputDirectory=$directory.Substring($root.Length + 1)
            Views=@($shot.view); DayHour=$shot.hour; Seed=$recipe.seed
            PrepareFrames=$recipe.prepare_frames; ExtraArguments=$cameraArguments
        }
        & (Join-Path $PSScriptRoot 'capture_city_200k.ps1') @parameters
        $manifest = Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $directory 'capture-manifest.json') | ConvertFrom-Json
        if ($manifest.executable_sha256 -ne $exeHash -or
            (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $exeHash) {
            throw 'Executable changed during capture; restart with one consistent build.'
        }
        $capture = $manifest.captures[0]
        $png = Join-Path $output ($shot.id + '.png')
        $jpg = Join-Path $output ($shot.id + '.jpg')
        Move-Item -LiteralPath $capture.png -Destination $png
        $capture.png = $png
        $manifest | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 -LiteralPath (Join-Path $directory 'capture-manifest.json')
        $sourceImage = [Drawing.Image]::FromFile($png)
        try {
            if ($sourceImage.Width -ne $recipe.width -or $sourceImage.Height -ne $recipe.height) {
                throw "Unexpected capture resolution: $($sourceImage.Width)x$($sourceImage.Height)"
            }
            $sourceImage.Save($jpg, $jpegCodec, $jpegParameters)
        } finally { $sourceImage.Dispose() }
        $captures += [ordered]@{
            id=$shot.id; group=$shot.group; hour=$shot.hour; camera=$shot.camera
            png=$png; png_sha256=$capture.png_sha256
            review_jpg=$jpg; review_jpg_sha256=(Get-FileHash -LiteralPath $jpg -Algorithm SHA256).Hash
            details=(Join-Path $directory 'capture-manifest.json')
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
        foreach ($group in @('city','housing','rail')) {
            $images = @($captures | Where-Object group -eq $group | ForEach-Object { $_.review_jpg })
            $contextPath = Join-Path $output ("context-$group.txt")
            @($recipe.context, "Review group: $group. Fixed camera coordinates use radians for yaw/pitch.",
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
