param(
    [Parameter(Mandatory)][string]$Dumpbin,
    [Parameter(Mandatory)][string]$Dll,
    [string]$Baseline
)

$ErrorActionPreference = 'Stop'
if (-not $Baseline) {
    $Baseline = Join-Path $PSScriptRoot 'AsaApi-v3.3-exports.txt'
}
$dump = & $Dumpbin /nologo /exports $Dll
if ($LASTEXITCODE -ne 0) {
    throw "dumpbin /exports failed with exit code $LASTEXITCODE for $Dll"
}

# dumpbin may append the undecorated spelling after the name. Only the PE name is part of the ABI.
$actual = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
$nameCount = $null
foreach ($line in $dump) {
    if ($line -cmatch '^\s*(\d+) number of names\s*$') {
        $nameCount = [int]$Matches[1]
    }
    if ($line -cmatch '^\s*\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') {
        [void]$actual.Add($Matches[1])
    }
}
if ($actual.Count -eq 0 -or $actual.Count -ne $nameCount) {
    throw "Could not read all named exports from $Dll ($($actual.Count) parsed, $nameCount reported)"
}

$expected = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($name in Get-Content -LiteralPath $Baseline) {
    [void]$expected.Add($name)
}
$missing = @($expected | Where-Object { -not $actual.Contains($_) } | Sort-Object)
$added = @($actual | Where-Object { -not $expected.Contains($_) } | Sort-Object)
if ($missing.Count -or $added.Count) {
    $difference = @($missing | ForEach-Object { "Missing export $_" }) +
        @($added | ForEach-Object { "Unexpected export $_" })
    throw ($difference -join [Environment]::NewLine)
}

Write-Host "AsaApi matches all $($actual.Count) named v3.3 exports."
