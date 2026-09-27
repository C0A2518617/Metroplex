function Read-MetroplexBuildIdentity {
    param([Parameter(Mandatory=$true)][string]$Executable)

    if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) {
        throw "Missing executable for build identity: $Executable"
    }
    $contents = [System.Text.Encoding]::ASCII.GetString(
        [System.IO.File]::ReadAllBytes($Executable))
    $markers = [regex]::Matches($contents, 'METROPLEX_PACKAGE_IDENTITY_V1\|')
    if ($markers.Count -ne 1) {
        throw "Expected one embedded package identity marker, found $($markers.Count): $Executable"
    }
    $pattern = 'METROPLEX_PACKAGE_IDENTITY_V1\|edition=(Full|Demo)\|steam=(ON|OFF)\|web_ui=(ON|OFF)\|configuration=(Release|Debug|RelWithDebInfo|MinSizeRel)\|END'
    $matches = [regex]::Matches($contents, $pattern)
    if ($matches.Count -ne 1 -or $matches[0].Index -ne $markers[0].Index) {
        throw "Malformed embedded package identity in executable: $Executable"
    }
    return [pscustomobject]@{
        edition = $matches[0].Groups[1].Value
        steam = $matches[0].Groups[2].Value
        webUi = $matches[0].Groups[3].Value
        configuration = $matches[0].Groups[4].Value
    }
}

function Read-MetroplexCacheIdentity {
    param([Parameter(Mandatory=$true)][string]$Cache)

    if (-not (Test-Path -LiteralPath $Cache -PathType Leaf)) {
        throw "Missing configured build cache: $Cache"
    }
    $contents = Get-Content -LiteralPath $Cache -Raw
    $values = @{}
    foreach ($entry in @(
            @('METROPLEX_DEMO_BUILD', 'BOOL'),
            @('METROPLEX_ENABLE_STEAM', 'BOOL'),
            @('METROPLEX_ENABLE_WEB_UI', 'BOOL'),
            @('CMAKE_BUILD_TYPE', 'STRING'),
            @('CMAKE_HOME_DIRECTORY', 'INTERNAL'))) {
        $key = $entry[0]
        $type = $entry[1]
        $match = [regex]::Match($contents, "(?m)^${key}:${type}=([^`r`n]+)`r?$")
        if (-not $match.Success) { throw "Missing $key in configured build cache" }
        $values[$key] = $match.Groups[1].Value
    }
    foreach ($key in @('METROPLEX_DEMO_BUILD', 'METROPLEX_ENABLE_STEAM',
            'METROPLEX_ENABLE_WEB_UI')) {
        if ($values[$key] -notmatch '^(ON|OFF)$') {
            throw "Invalid $key in configured build cache: $($values[$key])"
        }
    }
    return [pscustomobject]@{
        edition = if ($values['METROPLEX_DEMO_BUILD'] -eq 'ON') { 'Demo' } else { 'Full' }
        steam = $values['METROPLEX_ENABLE_STEAM']
        webUi = $values['METROPLEX_ENABLE_WEB_UI']
        configuration = $values['CMAKE_BUILD_TYPE']
        sourceRoot = [System.IO.Path]::GetFullPath($values['CMAKE_HOME_DIRECTORY'])
    }
}
