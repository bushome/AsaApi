# No null dereference in static destructors at shutdown

**Category:** bug fix · **Affects:** server shutdown

## Problem

When the API DLL detaches, it releases its game API object and leaves the pointer null. The C runtime runs static destructors after that, and both the timer and the HTTP request singletons then used that pointer to remove their callbacks: a null dereference during process teardown whenever either singleton had been created.

## Change

The destructors skip removing their callbacks when the game API is already gone. The command list they would have touched is being torn down with the process anyway.

## Compatibility

No change for plugins.

## How to verify it yourself

This shows up only at process exit and only intermittently, so it can't be reproduced reliably. It was found and verified by reading the code.

What you can check: stop the server (RCON `DoExit`) with a plugin loaded that uses API timers or HTTP requests. On the fork, no new crash report appears under `ShooterGame\Saved` at shutdown.

## Testing

No separate test: the change only touches the shutdown path, after every plugin has unloaded. It is part of every build of this fork since it was added.
