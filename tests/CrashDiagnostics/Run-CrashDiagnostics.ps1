# Builds and runs the crash diagnostics test. Run from a Developer PowerShell for VS 2026 (needs cl.exe).
$ErrorActionPreference = 'Stop'

Get-Command cl.exe -ErrorAction Stop | Out-Null
$private = Join-Path $PSScriptRoot '..\..\AsaApi\Core\Private'
$harness = Join-Path $PSScriptRoot 'CrashDiagnosticsTests.cpp'
$output = Join-Path ([System.IO.Path]::GetTempPath()) ("AsaApi-CrashDiagnostics-" + [Guid]::NewGuid())
New-Item -ItemType Directory -Path $output | Out-Null

Push-Location $output
try {
    $compilerArgs = @(
        '/nologo', '/EHsc', '/MD', '/O2', '/std:c++20', '/utf-8', '/DUNICODE', '/D_UNICODE', '/DNOMINMAX'
        "/I$private", $harness, (Join-Path $private 'CrashDiagnostics.cpp'), '/FeCrashDiagnosticsTests.exe'
    )
    & cl.exe @compilerArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Compiling the crash diagnostics test exited with code $LASTEXITCODE."
    }

    foreach ($mode in 'enabled', 'disabled', 'missing', 'attach-failed') {
        & .\CrashDiagnosticsTests.exe (Join-Path $output $mode) $mode
        if ($LASTEXITCODE -ne 0) {
            throw "The $mode test exited with code $LASTEXITCODE."
        }
    }
    "All crash diagnostics tests passed. Logs are in $output"
}
finally {
    Pop-Location
}
