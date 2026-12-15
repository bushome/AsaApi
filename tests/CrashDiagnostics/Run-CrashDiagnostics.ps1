# Builds and runs the crash diagnostics test. Needs Visual Studio with the C++ desktop workload.
$ErrorActionPreference = 'Stop'

# The test needs the x64 compiler. A plain Developer PowerShell starts with the x86 one, so switch if needed.
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64') {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw 'Visual Studio was not found. Install it with the C++ desktop workload, or run this from an x64 Native Tools prompt.'
    }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) {
        throw 'No Visual Studio install with the x64 C++ tools was found.'
    }
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -Arch amd64 -HostArch amd64 | Out-Null
}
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
