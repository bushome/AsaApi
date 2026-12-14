# Defensive check in static destructors at shutdown

**Category:** defensive change (not a reproduced bug) · **Affects:** server shutdown

## What the code does

When the API DLL detaches, it releases its game API object and leaves the pointer null. The timer and HTTP request singletons remove their callbacks in their destructors, through that pointer. If the C runtime ran those destructors after the detach, that would be a null dereference.

## Testing so far

A clean shutdown on the stock 2.11 DLL exited normally, with no application error in the Windows event log. The likely reason is that the server process ends without running these destructors in that order, so the path is never reached in practice. This was not reproduced as a crash.

## Change

The destructors skip removing their callbacks when the game API is already gone. It costs nothing when the path isn't reached and removes the risk if a future build tears down differently. It's kept as a defensive change, not listed as a fixed crash.

## Compatibility

No change for plugins.

## How to verify it yourself

Stop the server (RCON `DoExit`) with a plugin loaded that uses API timers or HTTP requests, on the stock DLL and on this fork. Both should exit cleanly; check Windows Event Viewer > Windows Logs > Application for an "Application Error" naming `ArkAscendedServer.exe`. If you ever see one on stock at shutdown, please report it.
