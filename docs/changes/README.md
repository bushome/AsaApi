# Changes in this fork

Each change made in this fork against AsaApi 2.11 has a page here: the problem, what changed, what it means for server owners and plugin authors, and how it was tested. The repository [README](../../README.md) lists them in short; [TESTING.md](../../TESTING.md) has the test environment and the full results.

New changes get a page here when they are added.

- **[AsaApi 3.0 release milestone](asaapi-3.0.md)** — cumulative changes, new diagnostics and worker pooling, compatibility and the final release verification checklist.
- [AsaApi 3.1 compatibility](asaapi-3.1.md) for ASA 103.5, including receiver changes and cache setup.
- AsaApi 3.2: [hooks and plugin unloading](hook-chain-and-unload.md), [HTTP responses and callbacks](http-responses-and-callbacks.md).
- AsaApi 3.4 adds [direct shared logging](logging-library.md) and a [plugin developer migration guide](../plugin-logging-migration.md).

## Bug fixes

- [RCON `map.setserverid` with a non-numeric argument](rcon-setserverid.md)
- [`SuppressHttpErrors` and `DeleteOldLogs.MaxAge` read from `settings`](config-settings-keys.md)
- [Thread-safe timer list; removed timers no longer fire](timer-thread-safety.md)
- [A default messaging manager is always available](default-messaging-manager.md)
- [HTTP request threads catch every exception type](http-request-exceptions.md)
- [`config.json` read once and never fatal](config-read-once.md)
- [Async recurring timers stop when their plugin unloads](async-timers-on-unload.md)
- [No crash in static destructors at shutdown](shutdown-static-destructors.md) (reproduced by Fonzie584)
- [Hooks stay in place when another is removed, and a running plugin is not freed](hook-chain-and-unload.md) (3.2)
- [Cut-off HTTP responses count as failed; one plugin's callback can't lose another's response](http-responses-and-callbacks.md) (3.2)
- [Resources released on every path; a bad `PluginInfo.json` value can't leave a plugin running unnoticed](resource-ownership.md)
- [A plugin update that fails no longer repeats, loses the plugin or ends the server](failed-plugin-updates.md)
- [The offsets cache comes from the next address when one doesn't have it](cache-mirrors.md) (3.3)
- [HTTP form fields are encoded, and 201 and 202 replies keep their body](http-form-fields-and-replies.md) (3.3)
- [HTTPS works when a root certificate is not installed yet](https-missing-roots.md) (3.3)
- [Null checks in the helpers, hidden commands, old logs](helper-checks.md) (3.3)

## Performance

- [Offsets cache parsed once, in a single pass](cache-single-parse.md)
- [One hash lookup per offset and bitfield access](offset-single-lookup.md)
- [Plugins remember what they looked up](remembered-lookups.md) (3.3)
- [Script struct lookups cached per type](script-struct-cache.md)
- [Console log lines written on a background thread](async-console-log.md)

## Updates

- [A notice when a newer release is out](update-check.md)

## Game compatibility and headers

- [ASA 101.9 native signatures and field layouts](asa-101-compat.md) (ten more functions in 3.3)
- [Header fixes: `BoolIdentityConcept` and `FNPCSpawnEntry::EscortClass`](header-fixes.md)

## Dependencies and build

- [Updated dependencies, cache archive callbacks and build warnings](dependencies-and-build.md)

## Known limitation

- [The bundled logging library (spdlog 0.16.2 / fmt 4.1.0)](logging-library.md)
