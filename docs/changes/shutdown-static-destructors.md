# No crash in static destructors at shutdown

**Category:** bug fix · **Affects:** server shutdown

**Reproduced by:** Fonzie584

## Problem

When the API DLL detaches, it releases its game API object and leaves the pointer null. The C runtime runs static destructors after that, and both the timer and the HTTP request singletons then used that pointer to remove their callbacks. Once the timer singleton has been created, shutting the server down crashes with an access violation (`0xC0000005`) in `API::Timer::~Timer`.

The singleton only exists after something has used the timer, for example a plugin unloaded and loaded again. A plain start and stop never creates it, which is why a first clean-shutdown test on the stock DLL didn't show the crash.

## Change

The destructors skip removing their callbacks when the game API is already gone. The command list they would have touched is being torn down with the process anyway.

## Compatibility

No change for plugins.

## How to verify it yourself

Run on a test server, never live.

1. Start the server on the stock AsaApi 2.11.
2. Unload and load a plugin (`plugins.unload <name>`, then `plugins.load <name>`), or load any plugin that uses API timers.
3. Stop the server (RCON `DoExit`).
4. **Stock:** a crash at shutdown, access violation `0xC0000005` in `API::Timer::~Timer`. Check the game's crash report under `ShooterGame\Saved`, or Windows Event Viewer > Windows Logs > Application for an "Application Error" naming `ArkAscendedServer.exe`.
5. Repeat on this fork. **Fork:** the server exits normally.

## Testing

Reproduced on stock after a plugin unload and reload, and confirmed fixed with this change, by Fonzie584. An earlier plain start-and-stop test on stock exited cleanly, because the timer singleton hadn't been created.
