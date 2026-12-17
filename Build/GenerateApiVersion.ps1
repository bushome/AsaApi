param(
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Output
)
$ErrorActionPreference = 'Stop'
$raw = [IO.File]::ReadAllText($Source)
$match = [regex]::Match($raw, 'fork_build\s*=\s*"(?<version>\d+(?:\.\d+){1,3})"')
if (!$match.Success) { throw "Missing numeric fork_build release label in $Source." }
$version = $match.Groups['version'].Value
$parts = @($version.Split('.'))
foreach ($part in $parts) {
    if ([long]$part -gt 65535) { throw "Version component exceeds 65535 in $Source." }
}
while ($parts.Count -lt 4) { $parts += '0' }
$fixedVersion = ($parts | ForEach-Object { [int]$_ }) -join ','
$fileVersion = $parts -join '.'
$resource = @"
#include <winver.h>

1 VERSIONINFO
 FILEVERSION $fixedVersion
 PRODUCTVERSION $fixedVersion
 FILEFLAGSMASK VS_FFI_FILEFLAGSMASK
 FILEFLAGS 0
 FILEOS VOS_NT_WINDOWS32
 FILETYPE VFT_DLL
 FILESUBTYPE 0
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904b0"
        BEGIN
            VALUE "FileDescription", "AsaApi (ARK: Survival Ascended)"
            VALUE "FileVersion", "$fileVersion"
            VALUE "InternalName", "AsaApi"
            VALUE "OriginalFilename", "AsaApi.dll"
            VALUE "ProductName", "AsaApi - independently maintained fork"
            VALUE "ProductVersion", "$version"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x0409, 1200
    END
END
"@
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Output)) | Out-Null
if (!(Test-Path -LiteralPath $Output) -or [IO.File]::ReadAllText($Output) -cne $resource) {
    [IO.File]::WriteAllText($Output, $resource, [Text.Encoding]::Unicode)
}
