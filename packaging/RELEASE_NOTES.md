**AsaApi 3.4** updates the shared logger to spdlog 1.17.0 and fmt 12.2.1. Existing plugin DLLs keep using their original logging interface through the compatibility adapter. Plugins targeting 3.4 can use the new `AsaApiLogMessage` export to write to the shared log. The plugin-facing API version remains 2.11, the DLL product version is 3.4, and the Windows file version is 3.4.0.0.

- Existing plugins retain all 208 named v3.3 exports. The new shared logging export is at ordinal 209.
- The shared logger retains colored console output, rotation at 1 MB with five backups, and immediate file flush for info and higher levels. The Test Server 2 candidate passed compatibility and performance checks against v3.3.
- The core build pins POCO's PCRE2 dependency to 10.50 for upstream security fixes. [PCRE2 10.50 release notes](https://github.com/PCRE2Project/pcre2/releases/tag/pcre2-10.50)
- The SDK includes the public headers, the matching `AsaApi.lib`, and a Visual Studio sample. The sample pins fmt 12.2.1 in a vcpkg manifest and links it into the plugin. Plugins that import `AsaApiLogMessage` require AsaApi fork build 3.4 or later.
- The [plugin logging migration guide](https://github.com/bushome/AsaApi/blob/v3.4/docs/plugin-logging-migration.md) explains the SDK settings, replacing `Log::GetLog()` calls, and keeping spdlog for plugin-owned files.

### Install

1. Stop the server and extract `AsaApi-3.4.zip` into `ARK\ShooterGame\Binaries\Win64`.
2. Preserve your server's `config.json` and `ArkApi\Plugins\Permissions\config.json` if they already exist.
3. Start through `AsaApiLoader.exe` and check for `ARK:SA Api V2.11` followed by `Fork build 3.4`.

The runtime ZIP includes Permissions 2.1 and the OpenSSL 4.1 DLLs. Preserve any separately installed OpenSSL 3.x DLLs required by your plugins. Use an offsets cache for the exact dedicated server executable.

### Files

| File | Use |
|---|---|
| `AsaApi-3.4.zip` | Win64 server runtime with the loader, API DLL and PDB, default configs, OpenSSL DLLs, and Permissions. |
| `Version.dll` | Optional side loader. Place it next to `ArkAscendedServer.exe` and start the server normally when using this loader. |
| `AsaApi-SDK-3.4.zip` | Public headers, matched import library, and a sample plugin with pinned fmt. |
| `AsaApi.lib` | Standalone import library for developers using the matching source headers. |
| `RELEASE_NOTES.md` | Copy of these release notes. |
| `SHA256SUMS.txt` | SHA-256 checksums for the release files. |
