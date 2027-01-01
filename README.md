# AsaApi

Server API for **ARK: Survival Ascended** dedicated servers: loads C++ plugins and gives them access to the game's functions and data.

This is an independently maintained fork of [ArkServerApi/AsaApi](https://github.com/ArkServerApi/AsaApi), based on 2.11. It is not affiliated with the ArkServerApi team, and the changes in it are maintained here, separately from the upstream project.

## Releases

Packages are available on the [Releases](https://github.com/bushome/AsaApi/releases) page. See the 3.3 changes to [offsets lookups](docs/changes/remembered-lookups.md), the [cache download](docs/changes/cache-mirrors.md), [plugin updates that fail](docs/changes/failed-plugin-updates.md) and the [update check](docs/changes/update-check.md), the 3.2 changes to [hooks and unloading](docs/changes/hook-chain-and-unload.md) and [HTTP requests](docs/changes/http-responses-and-callbacks.md), the [3.1 compatibility notes](docs/changes/asaapi-3.1.md) for ASA 103.5 and the [3.0 change and verification notes](docs/changes/asaapi-3.0.md) for the preceding milestone.

AsaApi 3.4 retains **API compatibility 2.11** so plugins' `MinApiVersion` checks keep their meaning. The startup log shows `ARK:SA Api V2.11`, followed by `Fork build 3.4`. The DLL's product version is 3.4 and file version is 3.4.0.0. The [logging and SDK notes](docs/changes/logging-library.md) describe the new shared log export and the compatibility adapter for existing plugins.

### Plugin developers

Download `AsaApi-SDK-3.4.zip` from the [v3.4 release](https://github.com/bushome/AsaApi/releases/tag/v3.4) for the headers, matching import library and a buildable sample with fmt 12.2.1. The [logging migration guide](docs/plugin-logging-migration.md) covers project settings, replacing `Log::GetLog()` calls, and using private spdlog loggers for plugin-owned files. A plugin that imports `AsaApiLogMessage` requires this fork's v3.4 or later. Existing plugin DLLs can keep using the legacy logging interface.

- **Plugin compatibility:** the exported AsaApi functions stay compatible with 2.11. Update affected inline calls and rebuild plugins that use them. Use an offsets cache that matches the dedicated server executable and has been checked against these headers. [ASA 101.9 changes](docs/changes/asa-101-compat.md) · [ASA 103.5 changes](docs/changes/asaapi-3.1.md)
- **OpenSSL:** releases ship only the OpenSSL 4 DLLs (`libssl-4-x64.dll`, `libcrypto-4-x64.dll`). Plugins built against OpenSSL 3.x need the `-3` DLLs, which are not included; they should be rebuilt against 4.x.

## Changes from AsaApi 2.11

Each change has its own page in [docs/changes](docs/changes/README.md) with the problem, the change, compatibility notes and test results.

### Bug fixes

- RCON `map.setserverid` with a non-numeric argument no longer crashes the server. [Details](docs/changes/rcon-setserverid.md)
- `SuppressHttpErrors` and `DeleteOldLogs.MaxAge` are read from `settings`, where the config puts them. [Details](docs/changes/config-settings-keys.md)
- The timer list is thread-safe, and removed timers no longer fire. [Details](docs/changes/timer-thread-safety.md)
- A default messaging manager is always available; a missing `DefaultMessaging` target no longer crashes the server when a player joins. [Details](docs/changes/default-messaging-manager.md)
- HTTP request threads catch every exception type. [Details](docs/changes/http-request-exceptions.md)
- Plugin-dispatched chat, console and RCON commands, tick, timer and chat-message callbacks catch C++ exceptions and report the responsible command or module rather than letting the exception escape into the engine. [3.0 details](docs/changes/asaapi-3.0.md)
- `config.json` is read once, and a missing or broken config no longer stops the server from starting. [Details](docs/changes/config-read-once.md)
- Async recurring timers stop when their plugin unloads, and a plugin DLL is never freed while one of its callbacks runs. [Details](docs/changes/async-timers-on-unload.md)
- Removing one plugin's hook no longer detaches the other plugins' hooks on the same function, adding a hook no longer pauses the server's other threads, and a plugin that is still running isn't unloaded under itself. [Details](docs/changes/hook-chain-and-unload.md)
- An HTTP response that is cut off part-way counts as failed instead of succeeding with missing data, and an exception in one plugin's response callback no longer drops the other plugins' responses. [Details](docs/changes/http-responses-and-callbacks.md)
- A bad value in `PluginInfo.json` is found before the plugin's DLL is loaded, and an interrupted cache download no longer leaves files behind. [Details](docs/changes/resource-ownership.md)
- A plugin update that fails, for example because of a mistake in the plugin's unload code, no longer saves the world every few seconds, loses the plugin or ends the server; if the new version doesn't load, the old one is put back. [Details](docs/changes/failed-plugin-updates.md)
- The offsets cache is downloaded from the next address when one doesn't have it or has a broken file, and a server with a good local cache no longer waits a minute or two when no update can be fetched. [Details](docs/changes/cache-mirrors.md)
- The cache download, the update check and checked plugin requests no longer fail on a new server where Windows hasn't installed the needed root certificate yet. [Details](docs/changes/https-missing-roots.md)
- Form fields sent with `CreatePostRequest` are form encoded, and the body of a 201 or 202 reply reaches the plugin. [Details](docs/changes/http-form-fields-and-replies.md)
- Player helpers no longer crash on a player who is joining, leaving or dead; `RunHiddenCommand` hides the command. [Details](docs/changes/helper-checks.md)
- No crash at shutdown in the timer's static destructor after a plugin has been reloaded (reproduced by Fonzie584). [Details](docs/changes/shutdown-static-destructors.md)

### Performance

- The offsets cache is parsed once, in a single pass (verify-and-load about 1.3 s to 0.34 s). [Details](docs/changes/cache-single-parse.md)
- Each offset and bitfield access is a single hash lookup (about 330 ns to 170 ns). [Details](docs/changes/offset-single-lookup.md)
- Plugins built with the 3.3 headers look each offset up once and remember it (about 135 ns to 20 ns per access in a stand-alone benchmark), and blueprint paths are built once per class. [Details](docs/changes/remembered-lookups.md)
- Script struct lookups are cached per type (by Fonzie584). [Details](docs/changes/script-struct-cache.md)
- HTTP request workers are reused; inactive workers retire after 30 seconds. Set `MaxRequestThreads` under `settings` to bound concurrency (default `0`, no fixed cap). HTTPS verification for plugin requests is controlled by `VerifyHttpsCertificates`. [3.0 details](docs/changes/asaapi-3.0.md)
- Console log lines are written on a background thread (average per plugin log line 138–304 µs to 7–20 µs). `"AsyncConsoleLog": false` under `settings` restores the old behaviour. [Details](docs/changes/async-console-log.md)

### Crash diagnostics

- A best-effort exception context log identifies the active registered command/callback and plugin detour frames when available. It does not replace the engine's crash handling or attempt to recover access violations. [3.0 details](docs/changes/asaapi-3.0.md)

### Updates

- Optional: the API tells you when a newer release is out, in its log and, if you like, in Discord. It never downloads or replaces anything. Off by default; `"UpdateCheck": true` under `settings` turns it on. [Details](docs/changes/update-check.md)

### Game compatibility and headers

- Wrappers use the native signatures and field layouts introduced by ASA 101.9; test caches met every lookup the headers require on 101.9, 101.22 and 101.26. [Details](docs/changes/asa-101-compat.md)
- `BoolIdentityConcept` under `/Zc:__cplusplus` and `FNPCSpawnEntry::EscortClass`. [Details](docs/changes/header-fixes.md)

### Dependencies and build

- OpenSSL 4.1.1, zlib and classic MiniZip 1.4, Expat 2.11.0, the September 2026 Detours snapshot, POCO 1.15.4 and nlohmann/json 3.12.0; the cache archive opens through the API's own wide-path callbacks; build warnings cleared, including the C4005 `_CRT_SECURE_NO_WARNINGS` warning in every plugin build. [Details](docs/changes/dependencies-and-build.md)

### Logging

- The core DLL uses spdlog 1.17.0 and fmt 12.2.1. Its logging adapter preserves the v3.3 sink interface for existing plugins. [Details](docs/changes/logging-library.md)

## Testing

How this fork is tested: the test procedure, the game and API builds, every plugin on the test and live servers with its version, the results for each change, and what is not covered. See [TESTING.md](TESTING.md).

## Building

Visual Studio 2026 (v145 toolset) with vcpkg in manifest mode. OpenSSL 4.1.1 comes from the overlay port in `AsaApi/vcpkg_overlay_ports/openssl`. The release's OpenSSL DLLs are built from the same port by `packaging/openssl-dll` (`vcpkg install --triplet x64-windows` in that folder). Releases are built by GitHub Actions (`.github/workflows/release.yml`) when a `v<fork build>` tag is pushed.

## Logs

The API writes the following logs:

- `ShooterGame\Binaries\Win64\logs\ArkApi.log`: the API and plugin log.
- `ShooterGame\Saved\Logs`: crash logs.
- `ShooterGame\Binaries\Win64\logs\AsaApiCrashContext.log`: API exception context when `CrashDiagnostics` is enabled (default true).

## Plugin templates

- Community member TheMollusk has provided a template Visual Studio project [here](https://github.com/MolluskARK/ASA-Plugin-Template).
- Community member AuxJackDev has provided a plugin template for using msvc-wine to cross-build plugins from Linux [here](https://github.com/AuxJackDev/asa-plugin-template-linux).

## AI assistance

The code reviews and the changes in this fork were done with the help of AI models: Claude Opus 5.5 and GPT 6.2 Sol. Work from 2026-12-21 onward uses Claude Opus 5.6 in place of Opus 5.5. Every change is tested privately on a separate test server first, then runs on the maintainer's live production cluster, where it gets further review under real player load before and after release. The results and the steps to check them yourself are in [docs/changes](docs/changes/README.md) and [TESTING.md](TESTING.md).

The coding conventions and the review and testing process are documented in [bushome/standards](https://github.com/bushome/standards).

## History and credits

AsaApi was originally developed under the GSH organization's GitHub. From March 18th 2024 it was maintained by the `ArkServerApi` organization, made up of original contributors, which publishes the upstream project. AsaApi is heavily modified from the original ASE Server API by Michidu ([Michidu/ARK-Server-API](https://github.com/Michidu/ARK-Server-API)). This fork builds on their work; changes by other contributors are credited on their pages in [docs/changes](docs/changes/README.md).

## Disclaimers

- This is a community project that extends the official server executable distributed with the game. Studio Wildcard retains all ownership of the original server files, game copyrights, etc.
- Unless specified otherwise, AsaApi is distributed under the MIT license.

## License

This project is licensed under the MIT License. See the LICENSE file for details. The license includes the original copyright, as AsaApi was heavily modified from the original ASE Server API.
