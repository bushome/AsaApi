# Async recurring timers stop when their plugin unloads

**Category:** bug fix · **Affects:** plugins that use `RecurringExecute(..., async = true)`, hot reload

## Problem

An async recurring timer started a detached thread that kept no record of its identifier or plugin. `UnloadTimer`, `UnloadAllTimers` and plugin unload couldn't stop it, so after an unload (or a hot reload) it kept calling into the freed plugin DLL. An exception thrown from an async callback ended the server, because it escaped a detached thread.

## Change

- Async timers are registered with their identifier and plugin and wait on a condition variable, so `UnloadTimer`, `UnloadAllTimers` and plugin unload stop them at once instead of after the next interval.
- The worker releases the plugin's callback, and whatever it captured, before reporting that it is done.
- During plugin unload, async timers are cancelled and running callbacks get up to five seconds to finish. The same wait covers timers that a callback registers during the unload.
- If a callback outlasts the wait, or unloads its own plugin, the plugin is still unloaded (commands, hooks and timers removed) but its DLL stays in memory, with a warning, so no thread ever runs freed code. A pending replacement for that plugin stays staged until the server restarts.
- An exception from an async callback is logged instead of ending the server.
- The startup log names the plugin that starts each async timer.

## Compatibility

`Timer.h` gains one private, non-exported declaration; the class layout is unchanged, so plugins don't need rebuilding.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

Use the probe plugin in [tests/AsyncTimerProbe](../../tests/AsyncTimerProbe/README.md). Its README has the steps and the expected result on the stock DLL and on this fork: unload during an idle timer, during a short callback, during a callback longer than the 5-second wait, and during a failed load.

## Testing

A stand-alone logic test under ThreadSanitizer covers cancel, timeout, release before done, self-unload, counted timers and exceptions. In game: boot and runtime regression and `plugins.unload` / `plugins.load` of a plugin. A dedicated build was also tested for normal unload, a blocked callback, hot reload and failed initialisation. No plugin on the test cluster uses async timers, so the stop and timeout paths were not exercised in game. See [TESTING.md](../../TESTING.md#config-cache-and-timers).
