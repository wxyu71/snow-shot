# Inno Setup fills fixed-width VERSIONINFO placeholders with trailing ASCII
# spaces. Only remove those spaces, never leading whitespace, tabs or other
# characters. NSIS and other release-binary checks remain separate and strict.
function Assert-CommunityInnoResourceText {
    param(
        [Parameter(Mandatory)][string]$Property,
        [Parameter(Mandatory)][AllowNull()][AllowEmptyString()][string]$Actual,
        [Parameter(Mandatory)][string]$Expected
    )
    if ([string]::IsNullOrEmpty($Actual) -or -not [string]::Equals($Actual.TrimEnd([char]0x20), $Expected, [StringComparison]::Ordinal)) {
        throw "Inno installer metadata '$Property' is '$Actual'; expected '$Expected'."
    }
}

function Assert-CommunityInnoInstallerIdentity {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+-beta\.\d+$')][string]$Version,
        [Parameter(Mandatory)][ValidateSet('online','offline')][string]$Variant
    )
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "Missing Inno installer: $Path"
    }
    $info = [Diagnostics.FileVersionInfo]::GetVersionInfo((Resolve-Path -LiteralPath $Path).Path)
    $numeric = ($Version -split '-', 2)[0] + '.0'
    $expected = [ordered]@{
        CompanyName = 'Snow Shot Community'
        FileDescription = 'Snow Shot installer'
        FileVersion = $numeric
        # Inno Setup converts (C) to U+00A9 in version resource text.
        # https://jrsoftware.org/files/is5.5-whatsnew.htm (5.3.9)
        LegalCopyright = ('Copyright {0} 2025-2026 mg-chao' -f [char]0x00A9)
        ProductName = 'Snow Shot'
        ProductVersion = $Version
        OriginalFilename = "snow-shot-$Version-windows-x64-$Variant.exe"
    }
    # Evaluate every field before failing so the next CI run reports all
    # resource mismatches rather than stopping at the first padded field.
    $mismatches = [System.Collections.Generic.List[string]]::new()
    foreach ($property in $expected.Keys) {
        try {
            Assert-CommunityInnoResourceText -Property $property -Actual $info.$property -Expected $expected[$property]
        } catch {
            $mismatches.Add($_.Exception.Message)
        }
    }
    # Check VS_FIXEDFILEINFO as well as the textual FileVersion/ProductVersion.
    $fileNumeric = '{0}.{1}.{2}.{3}' -f $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart
    $productNumeric = '{0}.{1}.{2}.{3}' -f $info.ProductMajorPart, $info.ProductMinorPart, $info.ProductBuildPart, $info.ProductPrivatePart
    if ($fileNumeric -cne $numeric -or $productNumeric -cne $numeric) {
        $mismatches.Add("Inno installer numeric version mismatch: file=$fileNumeric product=$productNumeric expected=$numeric.")
    }
    if ($mismatches.Count -gt 0) {
        throw ($mismatches -join [Environment]::NewLine)
    }
    Write-Output "Verified Inno installer version resources: $Path"
}
