# `config.json` read once and never fatal

**Category:** bug fix · **Affects:** server owners

## Problem

`config.json` was opened and parsed separately in nine places at startup, and six of them had no protection against a bad file:

- A syntax error (a missing comma, an empty file) threw before the logger existed, so the server stopped with nothing in the log.
- A `config.json` without a `"settings"` block threw from every `config["settings"].value(...)` call.
- A missing `config.json` threw during API initialisation.
- A value of the wrong type (a string where a bool is expected) threw.

With the stock DLL, each of these ends in the loader's `Critical Loading Error!` and an empty API log.

## Change

The file is read once, and every setting is looked up through a helper that falls back to its default instead of throwing. What went wrong is logged as soon as the logger is up: an error for an unreadable or malformed file (with line and column for a syntax error), a warning for a missing file or a missing `"settings"` block.

## Compatibility

A correct `config.json` behaves exactly as before. Every setting is still read during startup only, so reading the file once does not change when a setting takes effect. `GetConfig()` keeps its signature and returns an empty object, not `false`, when the file can't be used.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

Keep a copy of your `config.json`, then try each case on the stock DLL and on this fork:

| Case | Stock | Fork |
|---|---|---|
| Delete one comma in `config.json` | The loader reports `Critical Loading Error!`; nothing in the API log | The server starts; the API log names the syntax error with line and column |
| Replace the file's content with `{ }` | Same failure | Starts on defaults, with a warning that `settings` is missing |
| Rename `config.json` | Same failure | Starts on defaults, with a warning that the file is missing |
| Your real file | Starts | Starts, same behaviour |

Restore your file afterwards.

## Testing

Stock DLL and this fork with a deleted comma, `{ }` (no `settings`), the file renamed, and the real file: the stock DLL aborted in all three broken cases with nothing in the API log; this fork booted and logged the cause. The real file behaved as before. See [TESTING.md](../../TESTING.md#config-cache-and-timers).
