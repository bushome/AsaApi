# A plugin update that fails no longer repeats, loses the plugin or ends the server

**Category:** bug fixes · **Affects:** server owners who update plugins with `<name>.dll.ArkApi`

## Problem

When a new `<name>.dll.ArkApi` appears, the API saves the world, unloads the plugin and loads the new DLL. If a step failed, often because of a mistake in the plugin itself:

- **`Plugin_Unload` threw an exception, or Windows didn't release the DLL:** the API tried again at every check, 5 seconds apart by default, for as long as the file was there. Each time it saved the world and ran the plugin's cleanup again, on a plugin that was already partly cleaned up.
- **`Plugin_Unload` threw something that isn't a `std::exception`:** nothing caught it, which ends the server.
- **The new version failed to load:** its DLL had already replaced the old one, so the plugin was gone.
- **The new DLL couldn't be read**, for example because it was still being uploaded: the plugin had already been unloaded and stayed that way.

## Change

- **A failed unload isn't repeated.** The plugin's hooks, commands and timers are removed, its DLL stays in memory, and the update is applied at the next server start. `plugins.unload` says that a restart is needed.
- **Every kind of exception** from `Plugin_Unload` is caught.
- **The old DLL is kept until the new version has loaded.** If the new version fails, the old one is put back and loaded.
- **A file that is still open elsewhere is left alone** until it can be read.
- **Other failures**, such as a full disk, are tried again after 1 minute, then 2, 4 and so on, up to an hour. A newer file is always tried at once.

An update that works the first time behaves as before. Reloading a plugin that other plugins depend on is still allowed.

A plugin that crashes the server outright, such as by reading memory it already freed, isn't covered.

## How to verify it yourself

On a test server, never live: [UnloadFailProbe](../../tests/UnloadFailProbe/README.md) fails on request and lists what to expect.

## Testing

The reload code before and after this change was compiled on Linux with stand-ins for the game, Windows and the plugins, and run through the same cases:

| Case | Before | After |
|---|---|---|
| Update that works | 1 world save, reloaded | the same |
| `Plugin_Unload` throws, 10 minutes | 120 world saves, cleanup run 120 times | 1 world save, cleanup run once |
| `Plugin_Unload` throws a number | process ended | as above |
| DLL can't be released, 10 minutes | 120 world saves, cleanup run 120 times | 1 world save, cleanup run once |
| New version fails to load | plugin gone | old version running |
| New DLL can't be copied | plugin gone, also once copying worked again | old version running, updated once copying worked again |

The waiting times are covered by [`tests/ReloadRetryTests.cpp`](../../tests/ReloadRetryTests.cpp).

On the test server (ASA 104.5, 24 December 2026), with the Visual Studio build and the usual plugins, using the probe:

| Probe mode | Result |
|---|---|
| `ok` | reloaded, 1 world save |
| `init` | the failure was logged and the old version loaded again |
| `unload` | 1 world save, `Plugin_Unload` run once, one warning; nothing more in the next 75 seconds. The waiting update was applied at the next start |
| `unload-int` | the same; the server kept running |

Not run on a server: a copy that fails, a DLL that can't be released, and a file that is still being uploaded.
