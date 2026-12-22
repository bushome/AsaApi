# Hooks stay in place when another plugin's hook is removed, and a running plugin isn't freed

**Since:** 3.2

## Problem

- Removing one plugin's hook detached every hook on that function and attached the others again. A failure part-way left the other plugins without their hooks, and every removal paused all of the server's threads.
- Adding a hook pauses the other threads for a moment. An exception in that time left them paused, and the API allocated memory and wrote to the log while a paused thread could own the lock for either.
- `plugins.unload` and the automatic reload freed the plugin's DLL at once, even when one of that plugin's hooks was still running further up the same call. A plugin that hooks the console command or RCON function, or `AGameState.DefaultTimer()` for the automatic reload, crashed the server when that call returned.

## Change

- Each hooked function is detoured once, to a small stub owned by the API. Every hook has its own stub as its original, and adding or removing a hook only repoints stubs. No other plugin's hook is touched.
- A removed hook's stub keeps leading to hooks that still exist, so calling its original stays safe after other plugins unload.
- Threads are opened before any of them is paused, and the API's own code doesn't allocate or log until they run again. They are always resumed, also after an exception.
- An unload is refused, before `Plugin_Unload` is called, when the plugin is still running on the calling thread. The command replies with the reason. The automatic reload warns once and leaves the update for the next restart.

## Compatibility

No exports change and plugins don't need a rebuild. Registering the same hook twice now does nothing (it used to make the hook call itself), and using one original variable for two different hooks is refused with an error.

## How to verify it yourself

Use the test plugin in [`tests/HookChainProbe`](../../tests/HookChainProbe/README.md); its README has the steps and expected results.

## Limits

The unload check covers the thread that asks for the unload. A hook on a function that the game calls from another thread isn't covered.

## Testing

On 21 December 2026, on a test server with ASA 103.5 and its usual plugins loaded:

- Three hooks on `AGameState.DefaultTimer()`: removing the middle one, then two of the three, then adding them back. The remaining hooks kept counting about one call a second throughout, and all three matched again afterwards.
- `plugins.unload` and `plugins.load` of the probe over RCON: worked, all three counting, no crash.
- Automatic reload while the probe's hooks were running: one warning, no world save, no reload, and the hooks kept counting. An earlier probe build whose hooks end in a jump, and so were no longer running, was reloaded normally.

On 22 December 2026, on 3.2 with a player online: the probe was unloaded and loaded again while the player bought and sold items in the shop. No crash, and the shop kept working.

Not tested: an unload refused over RCON or the in-game console (it uses the same check as the automatic reload).
