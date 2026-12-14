# AsyncTimerProbe (ASA) - test servers only

A small plugin that starts async recurring timers and long-running async callbacks, so you can check what happens to
them when the plugin unloads. Used for [Async recurring timers stop when their plugin unloads](../../docs/changes/async-timers-on-unload.md).

Build `AsyncTimerProbe.sln` (Release | x64) from this folder; it uses this repository's API headers and import library
(build `AsaApi.sln` first, or set `AsaApiDir` to another checkout). Copy `out\AsyncTimerProbe\` to
`ArkApi\Plugins\` on a test server.

On load it starts an async timer that logs a tick every 60 seconds, and registers one RCON command:

```
AsyncTimerProbe.Run short     start an async callback that runs for 4 seconds
AsyncTimerProbe.Run timeout   start an async callback that runs for 30 seconds (longer than the API's 5-second wait)
AsyncTimerProbe.Run sync      start a normal (game-thread) timer for three ticks
```

Its own unload removes only the RCON command and leaves the timers to the API, so the API's cleanup is what's tested.

## Checks

| Steps | Stock AsaApi 2.11 (expected from its code) | This fork |
|---|---|---|
| Load the probe, wait for a tick, `plugins.unload AsyncTimerProbe` | Ticks keep appearing in the log after the unload (the timer runs on in the freed DLL; the server can crash) | No ticks after the unload |
| `AsyncTimerProbe.Run short`, then unload within 4 seconds | Callback keeps running into freed code | Unload waits for the callback to finish (up to 5 s), then completes |
| `AsyncTimerProbe.Run timeout`, then unload | As above | After 5 s the plugin is unloaded but its DLL stays in memory, with a warning; a replacement DLL stays staged until the server restarts |
| Put a `fail-init.txt` containing `short` or `timeout` next to the DLL, then load | The failed load frees the DLL under a running callback | The callback is waited for, or the DLL is kept, as above |

Remove the probe and any `fail-init.txt` when you're done.
