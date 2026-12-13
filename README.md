# AsaApi
This project was originally developed under the GSH organization's GitHub.

## About
As of March 18th 2024, maintenance and development will be handled by the `ArkServerApi` organization consisting of at least 3 of the majority original contributing members to the `AsaApi` which started development late in 2023.

This is the continuation of `AsaApi` project as you always knew it. 
Updates will be provided in this repository, under the `ArkServerApi` organization.
Website: https://ark-server-api.com/resources/
Discord: https://discord.gg/2uRNp99M9r

## About this fork

This is a maintained fork of [ArkServerApi/AsaApi](https://github.com/ArkServerApi/AsaApi) (based on 2.11). This fork maintains its own fixes and game compatibility updates. The linked upstream pull requests document the original proposals and test results. Releases are on this fork's [Releases](https://github.com/bushome/AsaApi/releases) page and are labelled `2.11-bb.<n>`. The API version stays 2.11, so plugins' `MinApiVersion` checks work as before, and the startup log shows the fork build on the line after `ARK:SA Api V2.11`.

The exported AsaApi functions remain compatible with 2.11. Plugins that use inline wrappers changed for the ASA 101.9 update need to rebuild against these headers and update affected call sites. Use a cache that matches the dedicated server executable and has been validated against these headers.

**OpenSSL:** releases ship only the OpenSSL 4.1 DLLs (`libssl-4-x64.dll`, `libcrypto-4-x64.dll`). Plugins built against OpenSSL 3.x need the `-3` DLLs, which are not included; they should be rebuilt against 4.x. Install steps are in each release's notes. Releases are built by GitHub Actions (`.github/workflows/release.yml`) when a `v<fork build>` tag is pushed.

### Changes from upstream 2.11

Runtime and header fixes included in the fork

- [#97](https://github.com/ArkServerApi/AsaApi/pull/97) `map.setserverid` with a non-numeric argument no longer crashes the server.
- [#98](https://github.com/ArkServerApi/AsaApi/pull/98) `SuppressHttpErrors` and `DeleteOldLogs.MaxAge` are read from `settings`, where the config puts them.
- [#99](https://github.com/ArkServerApi/AsaApi/pull/99) The timer list is thread-safe, and removed timers no longer fire.
- [#101](https://github.com/ArkServerApi/AsaApi/pull/101) A default messaging manager is always available (an unavailable `DefaultMessaging` setting no longer crashes the server when a player joins).
- [#102](https://github.com/ArkServerApi/AsaApi/pull/102) HTTP request threads catch every exception type.
- [#89](https://github.com/ArkServerApi/AsaApi/pull/89), [#94](https://github.com/ArkServerApi/AsaApi/pull/94) Header fixes (`BoolIdentityConcept` under `/Zc:__cplusplus`, `FNPCSpawnEntry::EscortClass`).
- [#95](https://github.com/ArkServerApi/AsaApi/pull/95) Script struct lookups are cached per type (by Fonzie584).

Config, cache, timers, and build changes documented in [#104](https://github.com/ArkServerApi/AsaApi/pull/104)

- `config.json` is read once at startup, and a missing or broken config no longer stops the server from starting.
- The offsets cache is parsed once, in a single pass, and each offset or bitfield access is a single hash lookup (faster startup and lookups).
- During plugin unload, async recurring timers are cancelled and active callbacks can finish within a five-second wait. If a callback outlasts the wait or unloads its own plugin, the DLL stays loaded and any pending replacement remains staged until restart. The same wait covers timers registered by a callback during unload. [Issue #100](https://github.com/ArkServerApi/AsaApi/issues/100) · [PR #113](https://github.com/ArkServerApi/AsaApi/pull/113)
- OpenSSL 4.1.1, zlib and classic MiniZip 1.4, Expat 2.11.0, the September 2026 Detours snapshot, and nlohmann/json 3.12.0.
- Build warning clean-up, including the C4005 `_CRT_SECURE_NO_WARNINGS` warning in every plugin build.

Game compatibility and logging

- AsaApi wrappers use the updated native signatures and field layouts introduced by ASA 101.9. Test caches passed the full header lookup check on 101.9, 101.22, and 101.26. [PR #114](https://github.com/ArkServerApi/AsaApi/pull/114)
- Console log lines are written on a background thread instead of the thread that logs (usually the game thread). Measured per plugin log line: average 138-304 µs down to 7-20 µs, worst single line 42 ms down to 0.13 ms. [PR #106](https://github.com/ArkServerApi/AsaApi/pull/106) documents the measurements. `"AsyncConsoleLog": false` under `settings` restores the old behaviour.

### Outstanding: logging library update needs every plugin rebuilt

The API bundles spdlog 0.16.2 and fmt 4.1.0 (both from 2017) in `Core/Public/Logger`. Neither this fork nor upstream can update them on their own: the API hands its spdlog log sinks to every plugin's logger (`GetLogSinks()`), so the spdlog version is part of the interface between the API and plugins. A plugin built against different spdlog headers than the API it runs on would break. Updating means a new API version and every plugin rebuilt against the new headers at the same time, including closed-source plugins whose authors would have to ship new builds.

Two smaller improvements wait on the same kind of change, because they touch public headers that plugins compile against: caching resolved offsets at each call site (repeat offset lookups would take a few nanoseconds), and dropping a DLL name lookup made for every message.

The measured cost of logging turned out to be the console write, which this fork already moves off the game thread without a rebuild (see #106 above). The ABI transition is documented in [upstream issue #105](https://github.com/ArkServerApi/AsaApi/issues/105).

### Testing

How this fork is tested: the test procedure, the game and API builds, every plugin on the test and live servers with its version, the results for each change, and what is not covered. See [TESTING.md](TESTING.md).

### Building

Visual Studio 2026 (v145 toolset) with vcpkg in manifest mode. OpenSSL 4.1.1 comes from the overlay port in `AsaApi/vcpkg_overlay_ports/openssl`. The release's OpenSSL DLLs are built from the same port by `packaging/openssl-dll` (`vcpkg install --triplet x64-windows` in that folder).

## Notes:
- The API generates two types of logs, regular and crash logs, these logs are located in the denoted locations respectively.
- `\ARK\ShooterGame\Win64\logs\ArkApi.log`
- `\ARK\ShooterGame\Saved\Logs`

- To compile upstream AsaApi you need the `14.39.33519` platform toolset version (this fork builds with v145, see above)

## Template:
- Community member TheMollusk has provided a template Visual Studio project [here](https://github.com/MolluskARK/ASA-Plugin-Template).
- Community member AuxJackDev has provided a plugin template for using msvc-wine to cross-build plugins from linux [here](https://github.com/AuxJackDev/asa-plugin-template-linux).

## Disclaimers
- This is a community project aimed at extending the official server executable that is distributed with the game. Studio Wildcard retains all ownership over the original server files, game copyrights, etc.
- Unless specified otherwise, the `AsaApi` is distributed under the MIT license.

## License
This project is licensed under the MIT License. See the LICENSE file for details.
License corrections were added to to include the original copyright as the `AsaApi` was heavily modified from the original ASE Server Api originating from https://github.com/Michidu/ARK-Server-API
