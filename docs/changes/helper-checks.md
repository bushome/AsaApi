# Null checks in the helpers, hidden commands, old logs

**Category:** bug fixes · **Affects:** plugins built with the 3.3 headers, except where noted

## Changes

- **Player and world helpers** (`ArkApiUtils.h`, `MessagingManager.h`): a player who is joining or leaving has no player state or controller for a moment, and a dead one no character. `FindPlayerFromPlatformName`, `GetInventoryItemCount`, `SendServerMessageToAll`, `SpawnDino`, `GetGameData`, `FVectorToCoords` and others now check for that, and for a world that isn't there yet.
- **AsaApiUtils mod helpers** (`AsaApiModUtils.hpp`): an empty actor list no longer crashes the server, and the header can be included in more than one source file of a plugin.
- **`RunHiddenCommand`** set its flag in the plugin instead of in the API, so the command was never hidden. It now calls `AsaApiRunHiddenCommand` in `AsaApi.dll`. The function is looked up when it is used, so the plugin still loads on an API that doesn't have it.
- **Players who reconnect** (API): the old connection's logout no longer removes the new one from the list `FindPlayerFromEOSID` reads, and a connection that has lost its ID is no longer left in it.
- **Loading plugins** (API): a folder that can't be read is logged and no longer ends the server.
- **`DeleteOldLogs`** (API): a log file that can't be deleted, for example because another server has it open, no longer keeps the remaining old files from being deleted.
- **`FindProperty`** (API) compares names directly instead of turning each one into text.

## Testing

Checked for errors with Clang against the game headers, together with the maintainer's plugins. Not yet run on a server.
