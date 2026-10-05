param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('upload', 'download')]
    [string]$Action
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location -LiteralPath $repoRoot

function Invoke-Git {
    param([Parameter(ValueFromRemainingArguments = $true)][string[]]$GitArgs)
    & git @GitArgs
    if ($LASTEXITCODE -ne 0) {
        throw "git $($GitArgs -join ' ') failed with exit code $LASTEXITCODE"
    }
}

try {
    $topLevel = (& git rev-parse --show-toplevel 2>$null)
    if ($LASTEXITCODE -ne 0 -or -not $topLevel) {
        throw 'MetroplexのGitリポジトリを見つけられません。'
    }

    $branch = (& git branch --show-current).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $branch) {
        throw 'ブランチが選択されていません。detached HEADでは同期できません。'
    }

    $upstream = (& git rev-parse --abbrev-ref --symbolic-full-name '@{u}' 2>$null)
    if ($LASTEXITCODE -ne 0 -or -not $upstream) {
        throw "ブランチ '$branch' にupstreamがありません。GitHub上の対象ブランチを設定してください。"
    }
    $upstream = $upstream.Trim()

    Write-Host "ブランチ: $branch"
    Write-Host "同期先:   $upstream"

    $changes = @(& git status --porcelain)
    if ($LASTEXITCODE -ne 0) {
        throw 'git statusに失敗しました。'
    }

    if ($Action -eq 'upload') {
        if ($changes.Count -gt 0) {
            Write-Host ''
            Invoke-Git status --short
            Write-Host ''
            Write-Host '作業ツリーの変更をすべてコミットしてアップロードします。'
            $confirmation = Read-Host '続けますか? [y/N]'
            if ($confirmation -ine 'y') {
                Write-Host 'キャンセルしました。'
                exit 0
            }

            Invoke-Git add -A
            Invoke-Git commit -m 'Sync local changes from PC'
        }

        Invoke-Git push
        Write-Host ''
        Write-Host 'アップロードしました。'
        exit 0
    }

    if ($changes.Count -gt 0) {
        Write-Host ''
        Write-Host '未コミットの変更があります。先にコミットするか退避してください。'
        Invoke-Git status --short
        exit 1
    }

    Invoke-Git pull --rebase
    Write-Host ''
    Write-Host 'ダウンロードしました。'
    exit 0
}
catch {
    Write-Host "[ERROR] $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
