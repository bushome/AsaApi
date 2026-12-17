**AsaApi 3.0** is an independent fork maintenance milestone based on AsaApi 2.11. DLL product version 3.0, file version 3.0.0.0; the plugin-facing API compatibility number remains 2.11. This package includes Permissions 2.0 from its pinned release source. It brings together the previous fork's reliability, cache and dependency improvements with crash diagnostics, C++ command/callback exception containment, and pooled HTTP workers. See the [3.0 change notes](https://github.com/bushome/AsaApi/blob/master/docs/changes/asaapi-3.0.md). What changed, and how to check each change yourself: [docs/changes](https://github.com/bushome/AsaApi/blob/master/docs/changes/README.md). How it's tested: [TESTING.md](https://github.com/bushome/AsaApi/blob/master/TESTING.md).

> [!IMPORTANT]
> **OpenSSL: only the 4.1 DLLs are included.** `libssl-4-x64.dll` and `libcrypto-4-x64.dll` replace the 3.x DLLs that came with the official AsaApi release zip. A plugin built against OpenSSL 3.x loads `libssl-3-x64.dll` / `libcrypto-3-x64.dll` by name, so it will not load without them. Such plugins need rebuilding against OpenSSL 4.x. Unzipping this release does not remove any `-3` DLLs already in your `Win64` folder.

### Install

1. Stop the server.
2. Unzip into `ARK\ShooterGame\Binaries\Win64` (the zip's root is that folder).
3. Keep your own config files: if you already have `config.json` in `Win64` or `ArkApi\Plugins\Permissions\config.json`, don't overwrite them with the ones in the zip.
4. Keep `msdia140.dll` in `Win64` current yourself (see below).
5. Start the server through `AsaApiLoader.exe`. The API log shows `ARK:SA Api V2.11`, then `Fork build 3.0`.

### Files

| File | Use |
|---|---|
| `AsaApi-<build>.zip` | Unzips into `Win64`: `AsaApiLoader.exe`, `config.json`, the OpenSSL 4.1 DLLs, `ArkApi\AsaApi.dll` (with its `.pdb`) and the Permissions plugin in `ArkApi\Plugins\Permissions` 2.0 (built from the pinned [bushome/ASA-Plugins source](https://github.com/bushome/ASA-Plugins/tree/78a8f0a8bf2c83efafc4ed049ab3ab977979ba64)). |
| `Version.dll` | Optional side loader: put it next to `ArkAscendedServer.exe` and start the server normally instead of using `AsaApiLoader.exe`. Use one method, not both. |
| `AsaApi.lib` | For plugin developers: the import library to link plugins against. |

### msdia140.dll

Not included. The API loads `msdia140.dll` from `Win64` only when it reads the server's PDB (servers using the automatic cache download normally don't). Keeping it up to date is the server operator's job: take it from your Visual Studio install (`DIA SDK\bin\amd64\msdia140.dll`) when Visual Studio updates, or from https://github.com/bushome/ASABinaries, which is kept current.

Use the cache for the exact dedicated server executable. Plugins that use inline wrappers changed for ASA 101.9 need to rebuild against these headers and update affected call sites.
