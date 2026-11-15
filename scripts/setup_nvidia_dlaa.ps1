$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$destination = Join-Path $repo 'build/dependencies/nvidia-dlss'
$revision = '9981c6350dc58c0ce21f024fd65e31e851c31689'
$source = "https://raw.githubusercontent.com/NVIDIA/DLSS/$revision"
$runtime = 'lib/Windows_x86_64/rel/nvngx_dlss.dll'
$files = @(
    'LICENSE.txt'
    'include/nvsdk_ngx.h'
    'include/nvsdk_ngx_defs.h'
    'include/nvsdk_ngx_params.h'
    'include/nvsdk_ngx_helpers.h'
    'include/nvsdk_ngx_helpers_d3d.h'
    'lib/Windows_x86_64/x64/nvsdk_ngx_s.lib'
    $runtime
)
foreach ($file in $files) {
    $target = Join-Path $destination $file
    New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
    $temporary = "$target.download"
    Invoke-WebRequest -UseBasicParsing -Uri "$source/$file" -OutFile $temporary
    if ($file -eq $runtime) {
        $hash = (Get-FileHash -LiteralPath $temporary -Algorithm SHA256).Hash
        if ($hash -ne 'D00B5B0AB29C3CA101B70C3A5ECB3A01B7EF33766A3383A28A18623083E6123E') {
            throw "Unexpected NVIDIA DLSS DLL checksum: $hash"
        }
    }
    Move-Item -LiteralPath $temporary -Destination $target -Force
}
Write-Output "NVIDIA DLSS SDK is ready at $destination. Reconfigure the web-ui-release preset before building."
