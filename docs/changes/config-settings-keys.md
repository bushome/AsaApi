# `SuppressHttpErrors` and `DeleteOldLogs.MaxAge` read from `settings`

**Category:** bug fix · **Affects:** server owners

## Problem

Both keys ship under `"settings"` in `Configs/config.json`, but the API read them from the root of the file. Neither setting took effect: HTTP errors were never suppressed, and old logs were always deleted after 24 hours whatever `MaxAge` said.

## Change

- Both keys are read from `settings`.
- `SuppressHttpErrors` still falls back to the root of the file, the only place it was read from before, so a config that put it there keeps working.
- The lookup no longer throws when `config.json` is missing.

## Compatibility

A config written the documented way now behaves as documented. No change for plugins.

## Testing

`MaxAge` 48 with two log files back-dated 30 h and 60 h: the stock DLL deleted both, this fork kept the 30 h file and deleted the 60 h one. `SuppressHttpErrors: true` with a plugin webhook pointed at a host name that doesn't resolve: the stock DLL logged the HTTP error, this fork logged none. See [TESTING.md](../../TESTING.md#fixes).
