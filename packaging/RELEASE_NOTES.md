**AsaApi 3.3** finds the offsets cache more reliably, handles failed plugin updates safely, makes rebuilt plugins faster and can tell you when a new version is out. Plugins that work on 3.2 don't need a rebuild, but only plugins rebuilt with the 3.3 headers get the faster lookups and the new checks. The DLL product version is 3.3, the file version is 3.3.0.0, and the plugin-facing API version remains 2.11.

- **Offsets cache:** the default download address is now `https://cdn.bushome.dev/cache-alt/`, with the previous addresses as fallbacks. If an address doesn't have the file or has a broken one, the next one is tried at once. With a good local cache, a failed update check no longer holds up the start. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/cache-mirrors.md)
- **HTTPS on new servers:** the cache download no longer fails with `certificate verify failed` when Windows has not installed the needed root certificate yet. A refused certificate is logged with the host and the reason. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/https-missing-roots.md)
- **Failed plugin updates:** when a plugin fails to unload during an automatic update, the server no longer saves the world every few seconds or goes down. If the new version doesn't load, the old one is put back. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/failed-plugin-updates.md)
- **Update check (off by default):** set `UpdateCheck` to `true` to get one line in the API log when a newer release is out, and `UpdateWebhook` to get it in a Discord channel too. It never downloads or installs anything. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/update-check.md)
- **Mistakes in `PluginInfo.json`:** a value of the wrong type now stops that plugin from loading, with one log line that names the plugin and the mistake. Before, the plugin ran without the API being able to unload it. If a plugin stops loading after this update, look for that line. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/resource-ownership.md)
- **Permissions 2.1 is included:** an error in another plugin's permission callback no longer gets out of Permissions; it is logged once and the other callbacks still count. Your existing `config.json` keeps working.
- **`Version.dll`:** if `ArkApi\AsaApi.dll` is missing or can't be loaded, the server starts without the API and `logs\AsaApiLoader.log` says why. Before, it didn't start.

For plugin developers, after a rebuild with the 3.3 headers:

- **Faster field access and native calls:** each name is looked up once and remembered. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/remembered-lookups.md)
- **Null checks** in the player and world helpers, and `RunHiddenCommand` hides the command. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/helper-checks.md)
- **Ten game functions** that got another parameter in ASA 101.9 are now called with it, among them `PlayWeaponAnimation`, `MeetsEngramRequirements` and `GetJumpZVelocity`. Only `ApplyKinematicStaticHit` needs a change in your source. The airship's docking functions now give the airship's answer (they always said no), and `ClientReplicationSendNowThreshold`, which wrote to another field, is gone. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/asa-101-compat.md#ten-more-in-33)

Without a rebuild:

- **HTTP requests:** form fields are encoded correctly, and the body of a 201 or 202 reply reaches the plugin instead of the text `201 Created`. [Details](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/http-form-fields-and-replies.md)

Updating from 3.0 or earlier: plugins that use the inline accessors changed in 3.1 need call-site updates and a rebuild. [3.1 changes and cache setup](https://github.com/bushome/AsaApi/blob/v3.3/docs/changes/asaapi-3.1.md)

> [!IMPORTANT]
> **OpenSSL: only the 4.1 DLLs are included.** `libssl-4-x64.dll` and `libcrypto-4-x64.dll` replace the 3.x DLLs that came with the official AsaApi release zip. A plugin built against OpenSSL 3.x loads `libssl-3-x64.dll` / `libcrypto-3-x64.dll` by name, so it will not load without them. Such plugins need rebuilding against OpenSSL 4.x. Unzipping this release does not remove any `-3` DLLs already in your `Win64` folder.

### Install

1. Stop the server.
2. Unzip into `ARK\ShooterGame\Binaries\Win64` (the zip's root is that folder).
3. Keep your own config files: if you already have `config.json` in `Win64` or `ArkApi\Plugins\Permissions\config.json`, don't overwrite them with the ones in the zip.
4. If you keep a `config.json` from 3.2 or earlier, set `settings.AutomaticCacheDownload.DownloadCacheURL` to `https://cdn.bushome.dev/cache-alt/`. With automatic download disabled, copy the full verified `ArkApi\Cache` from a test instance on the same executable. To use the update check, add `"UpdateCheck": true` under `settings`.
5. Start through `AsaApiLoader.exe`. The API log shows `ARK:SA Api V2.11`, then `Fork build 3.3`.

### Files

| File | Use |
|---|---|
| `AsaApi-<build>.zip` | Unzips into `Win64`: `AsaApiLoader.exe`, `config.json`, the OpenSSL 4.1 DLLs, `ArkApi\AsaApi.dll` (with its `.pdb`) and the Permissions plugin in `ArkApi\Plugins\Permissions`, version 2.1 ([release](https://github.com/bushome/ASA-Plugins/releases/tag/Permissions-v2.1)). |
| `Version.dll` | Optional side loader: put it next to `ArkAscendedServer.exe` and start the server normally instead of using `AsaApiLoader.exe`. Use one method, not both. |
| `AsaApi.lib` | For plugin developers: the import library to link plugins against. |

Use the cache for the exact dedicated server executable. Plugins that use inline wrappers changed for ASA 101.9 need to rebuild against these headers and update affected call sites.
