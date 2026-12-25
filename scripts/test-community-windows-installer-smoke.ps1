#Requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or -not $env:RUNNER_TEMP) {
    throw 'Run only on an isolated GitHub Actions Windows runner.'
}
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$root = Join-Path $env:RUNNER_TEMP ('snow-nsis-production-' + [Guid]::NewGuid().ToString('N'))
$version = (& python (Join-Path $PSScriptRoot 'community_release.py') version)
if ($LASTEXITCODE -ne 0 -or $version -notmatch '^\d+\.\d+\.\d+-beta\.\d+$') { throw 'Invalid release version' }
$registration = 'Software\Snow Shot Community\SnowShot'
$upstreamRegistration = 'Software\Snow Apps\SnowShot'
$uninstall = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\SnowShot'
$keys = @($registration, $upstreamRegistration, $uninstall, ($uninstall + '_is1'))
function Get-RegistrationValue([string]$SubKey, [string]$Name) {
    foreach ($hive in @('CurrentUser','LocalMachine')) {
        foreach ($view in @('Registry64','Registry32')) {
            $baseKey = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
                [Microsoft.Win32.RegistryHive]$hive, [Microsoft.Win32.RegistryView]$view)
            try {
                $key = $baseKey.OpenSubKey($SubKey)
                if ($null -ne $key) {
                    try { [pscustomobject]@{ Hive = $hive; View = $view; Value = $key.GetValue($Name) } }
                    finally { $key.Dispose() }
                }
            } finally { $baseKey.Dispose() }
        }
    }
}
function Assert-CleanRegistration {
    foreach ($subKey in $keys) {
        if (@(Get-RegistrationValue $subKey '').Count -ne 0) {
            throw "Refusing to test over an existing Snow Shot registration: $subKey"
        }
    }
}
function Invoke-Installer([string]$Executable, [string[]]$Arguments) {
    $process = Start-Process -FilePath $Executable -ArgumentList $Arguments -PassThru -Wait
    try {
        if ($process.ExitCode -ne 0) { throw "Installer exit $($process.ExitCode): $Executable" }
    } finally { $process.Dispose() }
}
function Get-Installer([string]$Variant) {
    $file = Join-Path $build "snow-shot-$version-windows-x64-$Variant.exe"
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
    return $file
}
function Assert-Installed([string]$Directory, [string]$Variant) {
    $record = Get-Content -LiteralPath (Join-Path $Directory 'snow-shot-installation.json') -Raw | ConvertFrom-Json
    if ($record.version -cne $version -or $record.variant -cne $Variant) { throw 'Wrong installed identity' }
    $manifest = Get-Content -LiteralPath (Join-Path $build "snow-shot-$version-windows-x64-$Variant.manifest.json") -Raw | ConvertFrom-Json
    foreach ($entry in $manifest.InstallFiles) {
        $file = Join-Path $Directory $entry.Path
        if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or
            (Get-Item -LiteralPath $file).Length -ne $entry.Bytes -or
            (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $entry.Sha256) {
            throw "Installed bytes differ from approved stage: $($entry.Path)"
        }
    }
    $ocr = @(Get-ChildItem -LiteralPath (Join-Path $Directory 'bin/assets/ocr') -Recurse -File)
    if (($Variant -eq 'online' -and ($ocr.Count -ne 1 -or $ocr[0].Name -ne 'asset-manifest.json')) -or
        ($Variant -eq 'offline' -and $ocr.Count -le 1)) {
        throw 'Installed OCR payload does not match the selected variant'
    }
    $registrations = @(Get-RegistrationValue $uninstall 'DisplayVersion')
    if ($registrations.Count -ne 1 -or $registrations[0].Value -cne $version -or
        @(Get-RegistrationValue ($uninstall + '_is1') 'DisplayVersion').Count -ne 0) {
        throw 'Expected exactly one current NSIS uninstall registration'
    }
}
function Invoke-Nsis([string]$Executable, [string]$Directory) {
    Invoke-Installer $Executable @('/S', "/D=$Directory")
}
function Invoke-NsisUninstall([string]$Directory) {
    $uninstaller = Join-Path $Directory 'Uninstall Snow Shot.exe'
    Invoke-Installer $uninstaller @('/S', "_?=$Directory")
    if (Test-Path -LiteralPath (Join-Path $Directory 'bin/snow_shot.exe')) { throw 'NSIS uninstall failed' }
    Assert-CleanRegistration
}
Assert-CleanRegistration
New-Item -ItemType Directory -Path $root | Out-Null
try {
    foreach ($variant in @('online','offline')) {
        $installer = Get-Installer $variant
        $fresh = Join-Path $root "fresh-$variant"
        Invoke-Nsis $installer $fresh
        Assert-Installed $fresh $variant
        $sentinel = Join-Path $fresh 'community-user-data-sentinel.txt'
        'must survive upgrade' | Set-Content -LiteralPath $sentinel
        $next = if ($variant -eq 'online') { 'offline' } else { 'online' }
        Invoke-Nsis (Get-Installer $next) $fresh
        Assert-Installed $fresh $next
        if ((Get-Content -LiteralPath $sentinel -Raw).Trim() -cne 'must survive upgrade') {
            throw 'NSIS upgrade lost unowned user data'
        }
        Invoke-NsisUninstall $fresh
        Write-Output "Accepted official NSIS fresh install, variant transition and uninstall: $variant -> $next"
    }
} finally {
    # Runner teardown removes the isolated sandbox if an installer is still registered.
    # Never forcibly remove registry entries or installation files to disguise failure.
    $remaining = @($keys | ForEach-Object { Get-RegistrationValue $_ '' })
    if ($remaining.Count -eq 0 -and (Test-Path -LiteralPath $root)) {
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
