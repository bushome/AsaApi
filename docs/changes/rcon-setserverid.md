# RCON `map.setserverid` with a non-numeric argument

**Category:** bug fix · **Affects:** server owners using RCON

## Problem

`map.setserverid` converted its argument with `std::stoi` outside the command's `try` block. `map.setserverid abc`, or an id outside the `int` range, threw out of the RCON callback into the game's RCON handler and crashed the server.

## Change

The argument is parsed inside the existing `try`, so a bad value gets the normal "Failed to set server id" reply and a warning in the log.

## Compatibility

No change for plugins or configs.

## Testing

On the stock 2.11 DLL, `map.setserverid abc` over RCON crashed the server (unhandled C++ exception from `std::stoi` in `SetServerID`). On this fork the same command replies "Failed to set server id - invalid stoi argument", logs a warning and the server keeps running. See [TESTING.md](../../TESTING.md#fixes).
