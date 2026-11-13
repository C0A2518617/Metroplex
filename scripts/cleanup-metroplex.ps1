param([switch]$Preview)

$ErrorActionPreference = 'Stop'
$workspace = (Get-Item -LiteralPath (Split-Path -Parent $PSScriptRoot)).FullName
$outputRoot = Join-Path $workspace 'out'
$devRoot = Join-Path $workspace 'build\dev'
$releaseRoot = Join-Path $workspace 'build\web-ui-release'
$reparsePoint = [IO.FileAttributes]::ReparsePoint
$cacheNames = 'Cache', 'Code Cache', 'GPUCache', 'GrShaderCache', 'ShaderCache'
$benchmarkNames = 'hachiyo-20cycles-20261113', 'hachiyo-perf-loop-2026-11-13', 'far-glass-default-ab-2026-11-13'
$benchmarkRoots = $benchmarkNames | ForEach-Object { (Join-Path $outputRoot $_) + '\' }

function Get-SafeTree([string]$Path) {
    if (!(Test-Path -LiteralPath $Path -PathType Container)) { return }
    $root = Get-Item -LiteralPath $Path -Force
    $prefix = $workspace + '\'
    if (!$root.FullName.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Path outside Metroplex: $Path"
    }
    for ($ancestor = $root; $ancestor; $ancestor = $ancestor.Parent) {
        if ($ancestor.Attributes -band $reparsePoint) {
            throw "Linked directory in target path: $($ancestor.FullName)"
        }
    }
    $pending = [Collections.Generic.Stack[IO.DirectoryInfo]]::new()
    $pending.Push($root)
    while ($pending.Count) {
        $directory = $pending.Pop()
        foreach ($entry in $directory.EnumerateFileSystemInfos()) {
            if ($entry.Attributes -band $reparsePoint) { continue }
            if ($entry -is [IO.DirectoryInfo]) { $pending.Push($entry) }
            $entry
        }
    }
}

if (!(Test-Path -LiteralPath $releaseRoot -PathType Container)) {
    throw "Current web-ui-release build not found: $releaseRoot"
}

$pipelineFiles = [Collections.Generic.List[IO.FileInfo]]::new()
$webFiles = [Collections.Generic.List[IO.FileInfo]]::new()
foreach ($entry in Get-SafeTree $outputRoot) {
    if ($entry -isnot [IO.FileInfo]) { continue }
    if ($entry.Name -match '^\d+\.pso$' -and
        $entry.Directory.Name -eq 'PipelineCacheV1' -and $entry.Directory.Parent.Name -eq 'Metroplex') {
        $pipelineFiles.Add($entry)
        continue
    }
    foreach ($benchmarkRoot in $benchmarkRoots) {
        if (!$entry.FullName.StartsWith($benchmarkRoot, [StringComparison]::OrdinalIgnoreCase)) { continue }
        $relativePath = $entry.FullName.Substring($benchmarkRoot.Length)
        if ($relativePath -match '(?:^|\\)profile\\Metroplex\\webview2\\EBWebView\\(.+)$') {
            $parts = $Matches[1] -split '\\'
            for ($i = 0; $i -lt $parts.Length - 1; $i++) {
                if ($parts[$i] -in $cacheNames) {
                    $webFiles.Add($entry)
                    break
                }
            }
        }
        break
    }
}

$devFiles = @(Get-SafeTree $devRoot | Where-Object { $_ -is [IO.FileInfo] })
$removeDev = Test-Path -LiteralPath $devRoot -PathType Container
if ($removeDev) {
    $devDirectory = Get-Item -LiteralPath $devRoot -Force
    if ($devDirectory.FullName -ne $devRoot) { throw "Unexpected dev path: $devRoot" }
    $unsafe = Get-ChildItem -LiteralPath $devRoot -Recurse -Force | Where-Object {
        ($_.Attributes -band $reparsePoint) -or ($_.Name -match '\.mplxsave(?:\.bak)?$')
    } | Select-Object -First 1
    if ($unsafe) {
        Write-Warning "Skipping old build because it contains a link or save: $($unsafe.FullName)"
        $removeDev = $false
        $devFiles = @()
    }
}

function Show-Size([string]$Label, $Files) {
    $bytes = ($Files | Measure-Object -Property Length -Sum).Sum
    '{0}: {1:N0} files, {2:N2} GiB' -f $Label, $Files.Count, ($bytes / 1GB)
}

Write-Host "Metroplex: $workspace"
Show-Size 'Pipeline cache in out' $pipelineFiles
Show-Size 'WebView2 cache in the three benchmark folders' $webFiles
Show-Size 'Old build/dev' $devFiles
if ($Preview) { exit 0 }
if (!$pipelineFiles.Count -and !$webFiles.Count -and !$removeDev) { exit 0 }
if ((Read-Host 'Type DELETE to delete these targets permanently') -cne 'DELETE') { exit 0 }
if (Get-Process -Name '*metroplex*','ninja','cmake' -ErrorAction SilentlyContinue) {
    throw 'Close Metroplex and stop any active builds before running cleanup.'
}

$drive = [IO.Path]::GetPathRoot($workspace).Substring(0, 1)
$freeBefore = (Get-PSDrive -Name $drive).Free
$deleted = 0
$failed = 0
foreach ($group in $pipelineFiles, $webFiles) {
    foreach ($file in $group) {
        try {
            Remove-Item -LiteralPath $file.FullName -Force
            $deleted++
        } catch {
            Write-Warning $_.Exception.Message
            $failed++
        }
    }
}
if ($removeDev) {
    try {
        Remove-Item -LiteralPath $devRoot -Recurse -Force
        Write-Host 'Removed old build/dev.'
    } catch {
        Write-Warning $_.Exception.Message
        $failed++
    }
}
$freeAfter = (Get-PSDrive -Name $drive).Free
Write-Host ('Removed {0:N0} cache files. Drive free space increased by {1:N2} GiB.' -f $deleted, (($freeAfter - $freeBefore) / 1GB))
if ($failed) { exit 1 }
