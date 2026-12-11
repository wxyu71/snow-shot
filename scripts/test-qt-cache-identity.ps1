[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'

# Real build tools, isolated fake ABI records: no Qt download or build needed.
$root = Join-Path ([System.IO.Path]::GetTempPath()) (
    "snow-qt-cache-identity-$([guid]::NewGuid().ToString('N'))")
$previousOutput = $env:GITHUB_OUTPUT
try {
    foreach ($port in @('libpng', 'zlib')) {
        $dir = Join-Path $root "share/$port"
        New-Item -ItemType Directory -Path $dir -Force | Out-Null
        Set-Content -LiteralPath (Join-Path $dir 'vcpkg_abi_info.txt') -Value "$port=initial" -NoNewline
    }

    function Get-Identity {
        $outFile = Join-Path $root ([guid]::NewGuid().ToString('N') + '.txt')
        $env:GITHUB_OUTPUT = $outFile
        $reportFile = "$outFile.json"
        & (Join-Path $PSScriptRoot 'qt-cache-identity.ps1') -Architecture x64 -Configuration Release -DevelopmentModules -DependencyPrefix $root -IdentityReportPath $reportFile | Out-Null
        $entries = @(Get-Content -LiteralPath $outFile | Where-Object { $_ -match '^key=([0-9a-f]{64})$' })
        if ($entries.Count -ne 1) {
            throw "Expected one deterministic SHA256 Qt cache identity, got: $($entries -join ', ')"
        }
        $digest = $entries[0].Substring(4)
        $report = Get-Content -LiteralPath $reportFile -Raw | ConvertFrom-Json -AsHashtable
        if ($report.Digest -cne $digest -or -not $report.Inputs.Tools['cl.exe'] -or
            -not $report.Inputs.InstalledDependencyAbi['libpng']) {
            throw 'Qt identity report must expose the exact key and its component hashes.'
        }
        return $digest
    }

    $initial = Get-Identity
    if ((Get-Identity) -cne $initial) {
        throw 'Same inputs produced different Qt cache keys.'
    }

    Set-Content -LiteralPath (Join-Path $root 'share/libpng/vcpkg_abi_info.txt') -Value 'libpng=changed' -NoNewline
    $afterPngChange = Get-Identity
    if ($afterPngChange -ceq $initial) {
        throw 'Changing the installed libpng ABI did not invalidate Qt cache.'
    }

    Set-Content -LiteralPath (Join-Path $root 'share/zlib/vcpkg_abi_info.txt') -Value 'zlib=changed' -NoNewline
    if ((Get-Identity) -ceq $afterPngChange) {
        throw 'Changing the installed zlib ABI did not invalidate Qt cache.'
    }
    $oldCI = $env:CI
    $oldLane = $env:SNOW_CI_BUILD_LANE
    $oldPolicy = $env:SNOW_CI_NATIVE_QT_NO_LTCG
    try {
        $production = Get-Identity
        $env:CI = 'true'
        $env:SNOW_CI_BUILD_LANE = 'native'
        $env:SNOW_CI_NATIVE_QT_NO_LTCG = '1'
        $native = Get-Identity
        if ($native -ceq $production -or (Get-Identity) -cne $native) {
            throw 'Native-only Qt identity must be distinct and deterministic.'
        }
    } finally {
        $env:CI = $oldCI
        $env:SNOW_CI_BUILD_LANE = $oldLane
        $env:SNOW_CI_NATIVE_QT_NO_LTCG = $oldPolicy
    }
    Write-Information -InformationAction Continue -MessageData 'Qt cache identity regression: PASS (stable inputs, dependency ABI, native-only Qt policy)'
}
finally {
    if ($null -eq $previousOutput) {
        Remove-Item Env:GITHUB_OUTPUT -ErrorAction SilentlyContinue
    } else {
        $env:GITHUB_OUTPUT = $previousOutput
    }
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
