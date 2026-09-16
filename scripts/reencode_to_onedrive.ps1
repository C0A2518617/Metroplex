param(
    [string]$InputDirectory = (Join-Path $PSScriptRoot 'input'),
    [string]$OutputDirectory = 'C:\Users\toru3700X\OneDrive\Metroplex\_screenshot',
    [ValidateRange(1, 100)]
    [int]$JpegQuality = 90
)

$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing

New-Item -ItemType Directory -Path $InputDirectory -Force | Out-Null
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

$supportedExtensions = @('.png', '.jpg', '.jpeg', '.bmp', '.tif', '.tiff')
$files = @(
    Get-ChildItem -LiteralPath $InputDirectory -File -Recurse |
        Where-Object { $supportedExtensions -contains $_.Extension.ToLowerInvariant() }
)

if ($files.Count -eq 0) {
    Write-Host "No images found. Put images in: $InputDirectory"
    Start-Process explorer.exe -ArgumentList ('"{0}"' -f $InputDirectory)
    exit 0
}

$jpegCodec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() |
    Where-Object { $_.MimeType -eq 'image/jpeg' }

if (-not $jpegCodec) {
    throw 'JPEG encoder was not found.'
}

$encoderParameters = New-Object System.Drawing.Imaging.EncoderParameters(1)
$encoderParameters.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter(
    [System.Drawing.Imaging.Encoder]::Quality,
    [long]$JpegQuality
)

$converted = 0
$skipped = 0
$failed = 0

try {
    foreach ($file in $files) {
        try {
            $relativePath = $file.FullName.Substring($InputDirectory.TrimEnd('\').Length).TrimStart('\')
            $relativeDirectory = [System.IO.Path]::GetDirectoryName($relativePath)
            $targetDirectory = $OutputDirectory

            if ($relativeDirectory) {
                $targetDirectory = Join-Path $OutputDirectory $relativeDirectory
            }

            New-Item -ItemType Directory -Path $targetDirectory -Force | Out-Null
            $targetPath = Join-Path $targetDirectory ($file.BaseName + '.jpg')

            if ((Test-Path -LiteralPath $targetPath -PathType Leaf) -and
                ((Get-Item -LiteralPath $targetPath).LastWriteTimeUtc -ge $file.LastWriteTimeUtc)) {
                Write-Host "SKIP  $($file.Name)"
                $skipped++
                continue
            }

            $temporaryPath = Join-Path $targetDirectory ('.' + [guid]::NewGuid().ToString('N') + '.tmp')
            $image = [System.Drawing.Image]::FromFile($file.FullName)

            try {
                $bitmap = New-Object System.Drawing.Bitmap(
                    $image.Width,
                    $image.Height,
                    [System.Drawing.Imaging.PixelFormat]::Format24bppRgb
                )

                try {
                    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
                    try {
                        $graphics.Clear([System.Drawing.Color]::Black)
                        $graphics.DrawImage($image, 0, 0, $image.Width, $image.Height)
                    }
                    finally {
                        $graphics.Dispose()
                    }

                    $bitmap.Save($temporaryPath, $jpegCodec, $encoderParameters)
                }
                finally {
                    $bitmap.Dispose()
                }
            }
            finally {
                $image.Dispose()
            }

            Move-Item -LiteralPath $temporaryPath -Destination $targetPath -Force
            (Get-Item -LiteralPath $targetPath).LastWriteTimeUtc = $file.LastWriteTimeUtc
            Write-Host "OK    $($file.Name) -> $targetPath"
            $converted++
        }
        catch {
            if ($temporaryPath -and (Test-Path -LiteralPath $temporaryPath)) {
                Remove-Item -LiteralPath $temporaryPath -Force
            }
            Write-Warning "FAILED $($file.FullName): $($_.Exception.Message)"
            $failed++
        }
    }
}
finally {
    $encoderParameters.Dispose()
}

Write-Host ''
Write-Host "Converted: $converted  Skipped: $skipped  Failed: $failed"
Write-Host "Output: $OutputDirectory"

if ($failed -gt 0) {
    exit 1
}
