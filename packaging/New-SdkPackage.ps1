param(
    [Parameter(Mandatory)][string]$BinaryDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$api = Get-Item -LiteralPath (Join-Path $BinaryDirectory 'AsaApi.dll')
$importLibrary = Get-Item -LiteralPath (Join-Path $BinaryDirectory 'AsaApi.lib')
$source = Get-Content -Raw -LiteralPath (Join-Path $repo 'AsaApi/Core/Private/Ark/ArkBaseApi.cpp')
if ($source -notmatch 'fork_build\s*=\s*"(\d+(?:\.\d+){1,3})"') {
    throw 'The source does not define a numeric fork build version.'
}
$version = $Matches[1]
if ($api.VersionInfo.ProductVersion -cne $version) {
    throw "The SDK source is $version but AsaApi.dll is $($api.VersionInfo.ProductVersion)."
}

function Add-SdkDirectory($Archive, [string]$Directory, [string]$Prefix) {
    foreach ($file in Get-ChildItem -LiteralPath $Directory -File -Recurse) {
        $relative = [IO.Path]::GetRelativePath($Directory, $file.FullName).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($Archive, $file.FullName, "$Prefix/$relative")
    }
}

$output = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
$destination = Join-Path $output "AsaApi-SDK-$version.zip"
$temporary = "$destination.$([guid]::NewGuid().ToString('N')).partial"
try {
    $archive = [IO.Compression.ZipFile]::Open($temporary, [IO.Compression.ZipArchiveMode]::Create)
    try {
        Add-SdkDirectory $archive (Join-Path $repo 'AsaApi/Core/Public') 'include'
        # ArkApiUtils.h includes this header relative to the public include directory.
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, (Join-Path $repo 'AsaApi/Core/Private/Ark/Globals.h'), 'Private/Ark/Globals.h')
        $samplePath = Join-Path $PSScriptRoot 'sdk/SharedLogSample'
        foreach ($name in 'Plugin.cpp', 'PluginInfo.json', 'SharedLogSample.vcxproj', 'vcpkg.json') {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, (Join-Path $samplePath $name), "examples/SharedLogSample/$name")
        }
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $importLibrary.FullName, 'lib/AsaApi.lib')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, (Join-Path $PSScriptRoot 'sdk/README.md'), 'README.md')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, (Join-Path $repo 'LICENSE'), 'LICENSE')
    }
    finally {
        $archive.Dispose()
    }
    [IO.File]::Move($temporary, $destination)
}
finally {
    if (Test-Path -LiteralPath $temporary) {
        Remove-Item -LiteralPath $temporary
    }
}
Write-Output $destination
