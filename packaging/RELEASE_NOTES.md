**AsaApi 3.2** makes hooks, plugin unloading and HTTP requests more reliable. It includes everything in 3.1 for **ASA 103.5 (Steam build 27513674)** and uses the same offsets cache. No exports changed, so plugins that work on 3.1 don't need a rebuild. The DLL product version is 3.2, the file version is 3.2.0.0, and the plugin-facing API version remains 2.11.

- **Hooks:** removing one plugin's hook no longer detaches and re-adds the other plugins' hooks on that function. Adding a hook no longer pauses the server's other threads, which could freeze the server when a plugin such as a profiler pauses threads itself. [Details](https://github.com/bushome/AsaApi/blob/v3.2/docs/changes/hook-chain-and-unload.md)
- **Unloading:** `plugins.unload` and the automatic reload refuse to free a plugin whose hook is still running, which could crash the server. The reply or the log gives the reason. [Details](https://github.com/bushome/AsaApi/blob/v3.2/docs/changes/hook-chain-and-unload.md)
- **HTTP requests:** a response cut off part-way now counts as failed. Before, the plugin was told it succeeded, with missing data. An exception in one plugin's callback no longer drops other plugins' responses. [Details](https://github.com/bushome/AsaApi/blob/v3.2/docs/changes/http-responses-and-callbacks.md)

Updating from 3.0 or earlier: plugins that use the inline accessors changed in 3.1 need call-site updates and a rebuild. [3.1 changes and cache setup](https://github.com/bushome/AsaApi/blob/v3.2/docs/changes/asaapi-3.1.md)

> [!IMPORTANT]
> **OpenSSL: only the 4.1 DLLs are included.** `libssl-4-x64.dll` and `libcrypto-4-x64.dll` replace the 3.x DLLs that came with the official AsaApi release zip. A plugin built against OpenSSL 3.x loads `libssl-3-x64.dll` / `libcrypto-3-x64.dll` by name, so it will not load without them. Such plugins need rebuilding against OpenSSL 4.x. Unzipping this release does not remove any `-3` DLLs already in your `Win64` folder.

### Install

1. Stop the server.
2. Unzip into `ARK\ShooterGame\Binaries\Win64` (the zip's root is that folder).
3. Keep your own config files: if you already have `config.json` in `Win64` or `ArkApi\Plugins\Permissions\config.json`, don't overwrite them with the ones in the zip.
4. Keep `msdia140.dll` in `Win64` current yourself (see below).
5. On build 27513674 with automatic download enabled, set `settings.AutomaticCacheDownload.DownloadCacheURL` to `https://cdn.bushome.dev/cache-alt/`. With automatic download disabled, copy the full verified `ArkApi\Cache` from a test instance on the same executable. [Cache archive for 27513674](https://cdn.bushome.dev/cache-alt/d1b0891da66c75890d467a8a341187d07ddaedf556798e3befdc81c9b636b9a1.zip)
6. Start through `AsaApiLoader.exe`. The API log shows `ARK:SA Api V2.11`, then `Fork build 3.2`.

### Files

| File | Use |
|---|---|
| `AsaApi-<build>.zip` | Unzips into `Win64`: `AsaApiLoader.exe`, `config.json`, the OpenSSL 4.1 DLLs, `ArkApi\AsaApi.dll` (with its `.pdb`) and the Permissions plugin in `ArkApi\Plugins\Permissions` 2.0 (built from the pinned [bushome/ASA-Plugins source](https://github.com/bushome/ASA-Plugins/tree/78a8f0a8bf2c83efafc4ed049ab3ab977979ba64)). |
| `Version.dll` | Optional side loader: put it next to `ArkAscendedServer.exe` and start the server normally instead of using `AsaApiLoader.exe`. Use one method, not both. |
| `AsaApi.lib` | For plugin developers: the import library to link plugins against. |

### msdia140.dll

Not included. The API loads `msdia140.dll` from `Win64` only when it reads the server's PDB (servers using the automatic cache download normally don't). Keeping it up to date is the server operator's job: take it from your Visual Studio install (`DIA SDK\bin\amd64\msdia140.dll`) when Visual Studio updates, or from https://github.com/bushome/ASABinaries, which is kept current.

Use the cache for the exact dedicated server executable. Plugins that use inline wrappers changed for ASA 101.9 need to rebuild against these headers and update affected call sites.
