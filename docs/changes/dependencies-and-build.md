# Updated dependencies, cache archive callbacks and build warnings

**Category:** dependencies and build

## Dependencies

- OpenSSL 4.1.1, built from an overlay port in `AsaApi/vcpkg_overlay_ports/openssl`. Releases ship only the OpenSSL 4 DLLs (`libssl-4-x64.dll`, `libcrypto-4-x64.dll`); plugins built against OpenSSL 3.x need the `-3` DLLs, which are not included, and should be rebuilt against 4.x.
- zlib and classic MiniZip 1.4, Expat 2.11.0, the September 2026 Detours snapshot, POCO 1.15.4, nlohmann/json 3.12.0, on a current vcpkg baseline.

## Cache archive callbacks

The vcpkg MiniZip port stopped building its Windows file layer (`iowin32`) in 1.3.2, so the API no longer built. The cache archive is now opened through small file callbacks of its own that use `_wfopen_s` and 64-bit seek and tell, so wide (non-ASCII) install paths keep working without that optional part of MiniZip.

## Build

- Built with Visual Studio 2026 (v145 toolset).
- Build warnings cleared, including C4191 from the OpenSSL headers, and the C4005 `_CRT_SECURE_NO_WARNINGS` redefinition that appeared in every plugin build when a project already defines it.
- Releases are built by GitHub Actions when a `v<fork build>` tag is pushed. The zip unpacks into `ShooterGame\Binaries\Win64` and includes the Permissions plugin. AsaApi doesn't use `msdia140.dll`.
- The startup log shows the fork build on the line after `ARK:SA Api V2.11`.

## Compatibility

The API version stays 2.11, so plugins' `MinApiVersion` checks work as before.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

1. OpenSSL: in a PowerShell window, `Select-String -Path AsaApi.dll -Pattern 'OpenSSL 4' -SimpleMatch` (or check the version of `libssl-4-x64.dll` under Properties > Details).
2. Cache archive: stop the server, delete the API's cache folder, start again. The cache downloads and unzips, and the server reaches `InitGame`.
3. HTTPS: a plugin webhook posts with no HTTP or certificate warnings in the API log.
4. Startup log: the line after `ARK:SA Api V2.11` shows the fork build.

## Testing

Cache folder deleted, then boot (download and unzip), a player join and a plugin HTTPS webhook: all passed, with no HTTP or certificate warnings. The full plugin set was rebuilt and run with the json and warning changes, including third-party plugins built against the old headers. Non-ASCII install paths were not tested. See [TESTING.md](../../TESTING.md#config-cache-and-timers).
