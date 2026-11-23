param(
    [int]$OlderThanDays = 7,        # only directories not written for this many days
    [string]$NameLike = '*',        # e.g. 'q-*'
    [switch]$Apply                  # without it, only lists what would be removed
)
# out/ holds disposable captures and logs (never committed). Old runs of the quality/island
# scripts keep whole profiles (up to >1 GB each). Dry run by default.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$cutoff = (Get-Date).AddDays(-$OlderThanDays)
$total = 0.0
$rows = foreach($d in Get-ChildItem (Join-Path $root 'out') -Directory | Where-Object { $_.Name -like $NameLike -and $_.LastWriteTime -lt $cutoff }) {
    $mb = [math]::Round(((Get-ChildItem $d.FullName -Recurse -File -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum / 1MB), 0)
    $total += $mb
    [pscustomobject]@{ MB = $mb; Name = $d.Name; Written = $d.LastWriteTime.ToString('yyyy-MM-dd') }
    if($Apply) { Remove-Item -LiteralPath $d.FullName -Recurse -Force -ErrorAction SilentlyContinue }
}
$rows | Sort-Object MB -Descending | Select-Object -First 30 | Format-Table -AutoSize | Out-String | Write-Host
'{0} directories, {1:N1} GB {2}' -f @($rows).Count, ($total / 1024), $(if($Apply) { 'removed' } else { 'would be removed (add -Apply)' })
