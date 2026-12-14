# Thread-safe timer list; removed timers no longer fire

**Category:** bug fix · **Affects:** plugins that use `API::Timer` (`DelayExecute`, `RecurringExecute`, `UnloadTimer`)

## Problem

Three problems in the non-async path of `API::Timer`:

- The timer list had no lock, so `DelayExecute`, `RecurringExecute` or `UnloadTimer` called from a worker thread raced with `Update` on the game thread.
- `Update` iterated a copy of the list, so a timer removed by an earlier callback in the same pass was still called.
- Timers ran on `system_clock`, so a clock correction stalled them or made them fire in a burst.

## Change

- The list is guarded by a mutex that is never held while a callback runs or while a timer is destroyed.
- Removing a timer marks it cancelled, and `Update` checks that right before calling it.
- Timers use `steady_clock`.
- A recurring timer with a run count is dropped in the pass of its last run instead of one interval later, and a one-shot timer whose pass was cut short by a throwing callback is not run a second time.

## Compatibility

No change for plugins: the new members are private to the `Timer` instance inside `AsaApi.dll` and are only reached through the exported `*Internal` functions. Async recurring timers are covered separately in [Async recurring timers stop when their plugin unloads](async-timers-on-unload.md).

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

The race between threads can't be triggered on demand in game. What you can check in game is that timers behave as before:

1. Load a plugin that uses `API::Timer` (`DelayExecute` or `RecurringExecute`) with a known interval.
2. Check the log timestamps: the spacing matches the interval, nothing runs while the plugin is unloaded, and the first run after reloading comes at the right time.
3. A plugin whose callback removes another timer (`UnloadTimer`) in the same pass: on the fork the removed timer doesn't run again; on stock it can run once more.

The race itself was checked with a stand-alone copy of the timer code under ThreadSanitizer. That test will be added to `tests/` and linked here.

## Testing

Regression run with a plugin's self-rescheduling one-shot timers and an unlimited recurring timer (5-minute interval), unloaded for an hour and reloaded: same timing as the stock DLL. The cross-thread race can't be reproduced on demand in game; a stand-alone logic test under ThreadSanitizer covers it. See [TESTING.md](../../TESTING.md#fixes).
