param(
    [string]$OutDir = 'out/ui-probe',
    [int]$Population = 50000,
    [ValidateSet('flat', 'default')][string]$Terrain = 'flat',
    [double]$UiScale = 0.85,
    [double]$MinPx = 12,
    [int]$Port = 9222
)
# Launch the built game with WebView2 remote debugging, run scripts/ui_probe.cjs against it,
# then stop the game. Build first (.\build.bat build). Exit code: 0 ok, 2 text below MinPx, 1 failure.
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$out = [IO.Path]::GetFullPath((Join-Path $repo $OutDir))
New-Item -ItemType Directory -Force -Path "$out/profile/Metroplex" | Out-Null
@('version=2', 'graphics=1', 'width=1920', 'height=1080', 'vsync=false') |
    Set-Content (Join-Path $out 'profile/Metroplex/settings.ini') -Encoding ascii
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (!(Test-Path $exe)) { throw "Missing $exe. Run .\build.bat build first." }
$env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "--remote-debugging-port=$Port"
$env:LOCALAPPDATA = Join-Path $out 'profile'
$arguments = @("--perf-profile=`"$out/profile`"", "--play-city=$Population", '--perf-width=1920', '--perf-height=1080')
if ($Terrain -eq 'flat') { $arguments += '--flat-terrain' }
$game = Start-Process -FilePath $exe -ArgumentList $arguments -PassThru
try {
    $ready = $false
    for ($i = 0; $i -lt 40 -and -not $ready; $i++) {
        Start-Sleep 3
        try { $ready = (Invoke-WebRequest "http://127.0.0.1:$Port/json" -UseBasicParsing -TimeoutSec 2).StatusCode -eq 200 } catch { }
    }
    if (!$ready) { throw 'WebView2 debug port did not open within 120 seconds' }
    node (Join-Path $PSScriptRoot 'ui_probe.cjs') $out $Port $UiScale $MinPx
    exit $LASTEXITCODE
} finally {
    Stop-Process -Id $game.Id -ErrorAction SilentlyContinue
}
