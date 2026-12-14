# Console log lines written on a background thread

**Category:** performance · **Affects:** every plugin that logs

## Problem

Every plugin logger writes through the API's console sink on the thread that logs, which is usually the game thread. A Windows console write costs about 100 µs per line, and single lines took up to 42 ms in tests (with `-oldconsole` or separate windows, console visible or minimised). A plugin logging a burst of lines stalls the game thread for that long.

## Change

The console sink copies the formatted line into a queue, and a worker thread writes it to the console with the same colours.

- The log file sink is unchanged and still synchronous, so the file is complete.
- Console lines still queued when the process exits are not shown; the file has them.
- Above 50,000 queued lines, further console lines are dropped and counted.
- `"AsyncConsoleLog": false` under `settings` in `config.json` restores the old behaviour.

## Compatibility

Plugins keep using the spdlog 0.16 sink interface they compile against, so no plugin needs rebuilding.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

Use the benchmark plugin in [tests/LogBench](../../tests/LogBench/README.md): run it on the stock DLL and on this fork with the same plugin binary and the same console setup, then compare the `plugin` and `console` rows. `"AsyncConsoleLog": false` under `settings` gives the old behaviour on the fork, so you can also compare on one build.

## Testing

Measured with a logging benchmark plugin on the test server, before and after, with the same unchanged plugin binary: 12 runs per build, covering `-oldconsole` and separate windows, console visible and minimised, 1,500 lines per run.

| Default plugin logger, per line | Before | After |
|---|---|---|
| Average | 138–304 µs | 7–20 µs |
| 1 in 100 lines | 0.27–5.0 ms | 12–52 µs |
| Worst single line | 0.8–42.3 ms | 34–126 µs |
| Console write alone (median) | 91–126 µs | 1.0–1.8 µs |

Also checked: console output normal and in colour, the API log complete, clean shutdown. Released as `v2.11-bb.2`. See [TESTING.md](../../TESTING.md#async-console-log).
