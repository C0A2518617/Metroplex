param([switch]$SkipBuild)

$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (-not $SkipBuild) {
    & (Join-Path $repo 'build.bat') build
    if ($LASTEXITCODE -ne 0) { throw 'web-ui-release build failed' }
}
$game = Join-Path $repo 'build/web-ui-release/bin/metroplex.exe'
if (-not (Test-Path -LiteralPath $game)) { throw "Missing game executable: $game" }
& $game '--play-city=new200k' '--npc-reference-man' '--npc-fast-shadows'
exit $LASTEXITCODE
