Fork build of AsaApi 2.11. It carries the fixes from the open upstream pull requests and #104; see the [README](https://github.com/bushome/AsaApi#about-this-fork) for the full list.

> [!IMPORTANT]
> **OpenSSL: only the 4.1 DLLs are included.** `libssl-4-x64.dll` and `libcrypto-4-x64.dll` replace the 3.x DLLs that came with the upstream API zip. A plugin built against OpenSSL 3.x loads `libssl-3-x64.dll` / `libcrypto-3-x64.dll` by name, so it will not load without them. Such plugins need rebuilding against OpenSSL 4.x. Unzipping this release does not remove any `-3` DLLs already in your `Win64` folder.

### Install

1. Stop the server.
2. Unzip into `ARK\ShooterGame\Binaries`, so the zip's `Win64` folder merges with the server's.
3. If you already have a `config.json`, keep yours: don't overwrite it with the one in the zip.
4. Start the server through `AsaApiLoader.exe`. The API log shows `ARK:SA Api V2.11`, then a `Fork build` line naming this release.

### Files

| File | Use |
|---|---|
| `AsaApi-<build>.zip` | The API in the `Win64` layout: `AsaApiLoader.exe`, `config.json`, the OpenSSL 4.1 DLLs, `msdia140.dll` and `ArkApi\AsaApi.dll` (with its `.pdb`). |
| `Version.dll` | Optional side loader: put it next to `ArkAscendedServer.exe` and start the server normally instead of using `AsaApiLoader.exe`. Use one method, not both. |
| `AsaApi.lib` | For plugin developers: the import library to link plugins against. |

Plugins built for API 2.11 work without rebuilding; no exported functions changed.
