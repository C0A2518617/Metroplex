param([string]$OutDir = 'out/ui-menu', [double]$UiScale = 0.85, [double]$MinPx = 12, [int]$Port = 9222, [int]$SeedSaves = 0)
# Launch the built game at the title screen with WebView2 remote debugging, run
# scripts/ui_menu_probe.cjs, then stop the game. Exit: 0 ok, 2 small text, 1 failure.
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
$out = [IO.Path]::GetFullPath((Join-Path $repo $OutDir))
Remove-Item -Recurse -Force $out -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force -Path "$out/profile/Metroplex" | Out-Null
@('version=2', 'graphics=1', 'width=1920', 'height=1080', 'vsync=false') |
    Set-Content (Join-Path $out 'profile/Metroplex/settings.ini') -Encoding ascii
if ($SeedSaves -gt 0) {
    # Copy the newest saves of the real profile so the load screen has entries to show.
    $source = Join-Path $env:LOCALAPPDATA 'Metroplex/saves'
    if (Test-Path $source) {
        $target = Join-Path $out 'profile/Metroplex/saves'
        New-Item -ItemType Directory -Force -Path $target | Out-Null
        Copy-Item (Join-Path $source '*') $target -Recurse -Force -Exclude 'cities' -ErrorAction SilentlyContinue
        $cities = Get-ChildItem (Join-Path $source 'cities') -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First $SeedSaves
        New-Item -ItemType Directory -Force -Path (Join-Path $target 'cities') | Out-Null
        foreach ($c in $cities) { Copy-Item $c.FullName (Join-Path $target 'cities') -Recurse -Force }
    }
}
$exe = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
$env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "--remote-debugging-port=$Port"
$env:LOCALAPPDATA = Join-Path $out 'profile'
$game = Start-Process -FilePath $exe -ArgumentList @("--perf-profile=`"$out/profile`"", '--perf-width=1920', '--perf-height=1080') -PassThru
try {
    $ready = $false
    for ($i = 0; $i -lt 40 -and -not $ready; $i++) {
        Start-Sleep 3
        try { $ready = (Invoke-WebRequest "http://127.0.0.1:$Port/json" -UseBasicParsing -TimeoutSec 2).StatusCode -eq 200 } catch { }
    }
    if (!$ready) { throw 'WebView2 debug port did not open within 120 seconds' }
    node (Join-Path $PSScriptRoot 'ui_menu_probe.cjs') $out $Port $UiScale $MinPx
    exit $LASTEXITCODE
} finally { Stop-Process -Id $game.Id -ErrorAction SilentlyContinue }
