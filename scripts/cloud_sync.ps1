param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('upload', 'download')]
    [string]$Action,
    [string]$Branch,
    [switch]$AllowMaster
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

function Select-DownloadBranch {
    param([string]$Target)

    Invoke-Git fetch --all --prune
    $localBranches = @(Invoke-Git for-each-ref '--format=%(refname:lstrip=2)' refs/heads)
    $remoteBranches = @(Invoke-Git for-each-ref '--format=%(refname:lstrip=2)' refs/remotes |
        Where-Object { $_ -notmatch '/HEAD$' })
    $current = (& git branch --show-current).Trim()

    if (-not $Target) {
        $choices = @($localBranches) + @($remoteBranches | Where-Object {
            $localBranches -cnotcontains $_.Substring($_.IndexOf('/') + 1)
        })
        Write-Host ''
        Write-Host 'ダウンロードするブランチを選んでください。'
        for ($i = 0; $i -lt $choices.Count; $i++) {
            $marker = if ($choices[$i] -ceq $current) { ' (現在)' } else { '' }
            Write-Host ("  {0}: {1}{2}" -f ($i + 1), $choices[$i], $marker)
        }
        $Target = (Read-Host "番号またはブランチ名 [Enter: $current]").Trim()
        if (-not $Target) {
            $Target = $current
        }
        else {
            $number = 0
            if ([int]::TryParse($Target, [ref]$number)) {
                if ($number -lt 1 -or $number -gt $choices.Count) {
                    throw '一覧にある番号を選んでください。'
                }
                $Target = $choices[$number - 1]
            }
        }
    }

    if ($localBranches -ccontains $Target) {
        Invoke-Git switch -- $Target
        return
    }

    $matches = @($remoteBranches | Where-Object { $_ -ceq $Target })
    if ($matches.Count -eq 0) {
        $matches = @($remoteBranches | Where-Object {
            $_.Substring($_.IndexOf('/') + 1) -ceq $Target
        })
    }
    if ($matches.Count -ne 1) {
        throw "ブランチ '$Target' が見つからないか、複数のリモートに存在します。リモート名/ブランチ名で指定してください。"
    }
    $remoteBranch = $matches[0]
    $localBranch = $remoteBranch.Substring($remoteBranch.IndexOf('/') + 1)
    if ($localBranches -ccontains $localBranch) {
        throw "ローカルブランチ '$localBranch' が既に存在します。その名前で選択してください。"
    }
    Invoke-Git switch -c $localBranch --track -- $remoteBranch
}

try {
    $topLevel = (& git rev-parse --show-toplevel 2>$null)
    if ($LASTEXITCODE -ne 0 -or -not $topLevel) {
        throw 'MetroplexのGitリポジトリを見つけられません。'
    }

    $changes = @(& git status --porcelain)
    if ($LASTEXITCODE -ne 0) {
        throw 'git statusに失敗しました。'
    }

    if ($Action -eq 'download') {
        if ($changes.Count -gt 0) {
            Write-Host '未コミットの変更があります。先にコミットするか退避してください。'
            Invoke-Git status --short
            exit 1
        }
        Select-DownloadBranch -Target $Branch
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

    if ($Action -eq 'upload') {
        if (($branch -ceq 'master' -or $branch -ceq 'main') -and -not $AllowMaster) {
            throw "ブランチ '$branch' への直接アップロードは禁止されています。作業ブランチを切ってから実行してください（例外時は -AllowMaster）。"
        }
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

    Invoke-Git pull --rebase
    Write-Host ''
    Write-Host 'ダウンロードしました。'
    exit 0
}
catch {
    Write-Host "[ERROR] $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
