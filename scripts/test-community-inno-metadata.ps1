#Requires -Version 7.0
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or -not $env:RUNNER_TEMP -or -not $env:SNOW_INNO_COMPILER) {
    throw 'Requires an isolated CI runner with the pinned Inno compiler.'
}
. (Join-Path $PSScriptRoot 'snow-community-inno-metadata.ps1')

function Assert-MetadataRejected {
    param([Parameter(Mandatory)][scriptblock]$Check, [Parameter(Mandatory)][string[]]$Property)
    $failure = $null
    try { & $Check } catch { $failure = $_.Exception.Message }
    foreach ($field in $Property) {
        if (-not $failure -or $failure -notlike "*metadata '$field'*") {
            throw "Expected metadata rejection for '$field'; got '$failure'."
        }
    }
}

Assert-CommunityInnoResourceText -Property CompanyName -Actual 'Snow Shot Community   ' -Expected 'Snow Shot Community'
foreach ($invalid in @('', ' Snow Shot Community', "Snow Shot Community`t", 'Snow Shot Community Evil', 'snow shot community', ('Snow Shot Community' + [char]0x200b))) {
    Assert-MetadataRejected -Property CompanyName -Check {
        Assert-CommunityInnoResourceText -Property CompanyName -Actual $invalid -Expected 'Snow Shot Community'
    }
}
$copyright = 'Copyright {0} 2025-2026 mg-chao' -f [char]0x00A9
Assert-CommunityInnoResourceText -Property LegalCopyright -Actual "$copyright   " -Expected $copyright
foreach ($invalidCopyright in @('Copyright (C) 2025-2026 mg-chao', ('Copyright {0} 2025-2026 someone else' -f [char]0x00A9))) {
    Assert-MetadataRejected -Property LegalCopyright -Check {
        Assert-CommunityInnoResourceText -Property LegalCopyright -Actual $invalidCopyright -Expected $copyright
    }
}
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$version = (& python (Join-Path $PSScriptRoot 'community_release.py') version | Out-String).Trim()
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^\d+\.\d+\.\d+-beta\.\d+$') {
    throw 'Invalid metadata fixture version.'
}
$numeric = ($version -split '-', 2)[0]
$base = Join-Path $env:RUNNER_TEMP ('snow-inno-metadata-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $base 'stage'
$output = Join-Path $base 'output'
$zip = Join-Path $base 'fixture.zip'
$manifest = Join-Path $base 'fixture.json'
New-Item -ItemType Directory -Path "$stage\bin",$output -Force | Out-Null
try {
    # Real production ISS and compiler; payload is intentionally non-executable
    # and never installed, signed, or uploaded. Only VERSIONINFO is tested.
    'metadata fixture' | Set-Content -LiteralPath "$stage\bin\snow-shot-updater.exe"
    'metadata fixture' | Set-Content -LiteralPath "$stage\bin\snow_shot.exe"
    'metadata fixture' | Set-Content -LiteralPath $zip
    '{}' | Set-Content -LiteralPath $manifest
    $hash = (Get-FileHash -LiteralPath $manifest -Algorithm SHA256).Hash.ToLowerInvariant()
    $iss = Join-Path $root 'snow_shot/packaging/community/SnowShot.iss'
    $icon = Join-Path $root 'snow_shot/resources/app-icon.ico'
    $fixtureFailures = [System.Collections.Generic.List[string]]::new()
    foreach ($variant in @('online','offline')) {
        & $env:SNOW_INNO_COMPILER "/DStageDir=$stage" "/DUpdateZip=$zip" "/DLocalManifest=$manifest" "/DManifestSha=$hash" "/DAppVersion=$version" "/DAppVersionNumeric=$numeric" "/DVariant=$variant" "/DOutputDir=$output" "/DAppIcon=$icon" $iss
        if ($LASTEXITCODE -ne 0) { throw "Inno $variant metadata fixture compilation failed." }
        $exe = Join-Path $output "snow-shot-$version-windows-x64-$variant.exe"
        try {
            Assert-CommunityInnoInstallerIdentity -Path $exe -Version $version -Variant $variant
        } catch {
            $fixtureFailures.Add("${variant}: $($_.Exception.Message)")
            continue
        }
        $otherVariant = if ($variant -eq 'online') { 'offline' } else { 'online' }
        Assert-MetadataRejected -Property OriginalFilename -Check {
            Assert-CommunityInnoInstallerIdentity -Path $exe -Version $version -Variant $otherVariant
        }
        $otherVersion = if ($version -ceq "$numeric-beta.999") { "$numeric-beta.998" } else { "$numeric-beta.999" }
        Assert-MetadataRejected -Property ProductVersion -Check {
            Assert-CommunityInnoInstallerIdentity -Path $exe -Version $otherVersion -Variant $variant
        }
        # One invocation must report both incorrect resource fields.
        Assert-MetadataRejected -Property @('ProductVersion','OriginalFilename') -Check {
            Assert-CommunityInnoInstallerIdentity -Path $exe -Version $otherVersion -Variant $otherVariant
        }
    }
    if ($fixtureFailures.Count -gt 0) {
        throw ($fixtureFailures -join [Environment]::NewLine)
    }
    Write-Output 'Both real Inno variant metadata fixtures passed positive and negative cases.'
} finally {
    Remove-Item -LiteralPath $base -Recurse -Force
}
