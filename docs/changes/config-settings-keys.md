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

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

**`MaxAge`**

1. In the API's `config.json`, set `"MaxAge": 48` under `settings` > `DeleteOldLogs`.
2. With the server stopped, copy two old API log files into `ShooterGame\Binaries\Win64\logs` and set their modified time to 30 and 60 hours ago (PowerShell: `(Get-Item <file>).LastWriteTime = (Get-Date).AddHours(-30)`).
3. Start the server. **Stock:** both files are deleted (the 24-hour default applies). **Fork:** the 30-hour file stays, the 60-hour file is deleted.

**`SuppressHttpErrors`**

1. Set `"SuppressHttpErrors": true` under `settings`.
2. Point any plugin's webhook or HTTP URL at a host name that doesn't resolve (for example `https://no-such-host.invalid/`) and make it send (most webhook plugins post on a player join).
3. **Stock:** the API log still shows the HTTP error. **Fork:** no API HTTP error is logged.

## Testing

`MaxAge` 48 with two log files back-dated 30 h and 60 h: the stock DLL deleted both, this fork kept the 30 h file and deleted the 60 h one. `SuppressHttpErrors: true` with a plugin webhook pointed at a host name that doesn't resolve: the stock DLL logged the HTTP error, this fork logged none. See [TESTING.md](../../TESTING.md#fixes).
