# UnloadFailProbe (ASA) - test servers only

A plugin that fails to load or unload on request, to check what the API does then. Used for the
[failed plugin update change](../../docs/changes/failed-plugin-updates.md).

Build `UnloadFailProbe.sln` (Release | x64) from this folder; it builds this repository's AsaApi first and links its
import library (set `UnloadFailProbeAsaApiDir` to use another checkout). Copy `out\UnloadFailProbe\` to
`ArkApi\Plugins\` on a test server, with `"AutomaticPluginReloading": true` under `settings` in AsaApi's config.json.

What it does is read from `mode.txt` in its plugin folder each time it loads or unloads:

| `mode.txt` | Effect |
|---|---|
| missing or `ok` | works |
| `init` | `Plugin_Init` throws once, then sets the file to `ok` |
| `unload` | `Plugin_Unload` throws an exception |
| `unload-int` | `Plugin_Unload` throws a number instead of an exception |

## Checks

For each row, write `mode.txt` first, then copy `UnloadFailProbe.dll` in its folder to `UnloadFailProbe.dll.ArkApi`.
Do them in this order: after `unload` the probe can't be reloaded until the server restarts.

| `mode.txt` | Expected |
|---|---|
| `ok` | `Reloaded plugin - UnloadFailProbe` |
| `init` | `Failed to reload plugin UnloadFailProbe`, then `Plugin UnloadFailProbe runs its old version` |
| `unload` | one world save, `Plugin_Unload` in the log once, `is applied at the next server start`, and nothing more after that |
| `unload-int`, after a restart | the same; the server keeps running |

AsaApi 3.2 and earlier: `init` leaves the plugin unloaded, `unload` repeats the world save at every check, and
`unload-int` ends the server.

Remove the probe when you're done.
