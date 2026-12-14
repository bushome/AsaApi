# RCON `map.setserverid` with a non-numeric argument

**Category:** bug fix · **Affects:** server owners using RCON

## Problem

`map.setserverid` converted its argument with `std::stoi` outside the command's `try` block. `map.setserverid abc`, or an id outside the `int` range, threw out of the RCON callback into the game's RCON handler and crashed the server.

## Change

The argument is parsed inside the existing `try`, so a bad value gets the normal "Failed to set server id" reply and a warning in the log.

## Compatibility

No change for plugins or configs.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

1. Start the server with the stock AsaApi 2.11 and connect over RCON.
2. Send `map.setserverid abc`.
3. **Stock:** the server crashes (unhandled C++ exception in `SetServerID`; a new crash report under `ShooterGame\Saved`).
4. Repeat on this fork. **Fork:** the reply is "Failed to set server id - invalid stoi argument", the API log has a warning, and the server keeps running.
5. A valid id (`map.setserverid 1`) works the same on both.

## Testing

On the stock 2.11 DLL, `map.setserverid abc` over RCON crashed the server (unhandled C++ exception from `std::stoi` in `SetServerID`). On this fork the same command replies "Failed to set server id - invalid stoi argument", logs a warning and the server keeps running. See [TESTING.md](../../TESTING.md#fixes).
