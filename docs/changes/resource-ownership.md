# Resources released on every path

**Category:** bug fixes

## Problem

Some files, handles and memory were released by hand, so an exception could skip the release.

- **Plugins:** `PluginInfo.json` values were converted after `Plugin_Init` had run. If one had the wrong type, such as text in `Dependencies` where a list belongs, the plugin was reported as failed while it kept running, and the API couldn't unload it.
- **Offsets cache download:** an exception while the archive was being unpacked left its temporary folder behind, and could leave the archive open.
- **Smaller cases:** the Windows certificate store, the crash log handle and the parsed command line.

## Change

- The plugin's information is read and its place in the plugin list reserved before the DLL is loaded. A bad value stops the plugin there.
- Each of these resources has an owner that releases it on every path. The temporary cache folder is removed unless the unpacking succeeds, after everything in it has been closed.
- The API's own PDB reader is gone. Nothing used it: the offsets come from the cache. AsaApi doesn't use `msdia140.dll`, and building it no longer needs the DIA SDK.

The crash log stays open until the process ends on purpose, because a crash can happen at any point, shutdown included.

## Compatibility

No changes to exports, headers or settings. Plugins don't need a rebuild.

A plugin whose `PluginInfo.json` has a wrong value type used to run without the API knowing about it. It now doesn't load, and the log says why.

## How to verify it yourself

On a test server, never live:

1. In a plugin's `PluginInfo.json`, set `"Dependencies": "x"` and start the server. The log shows an error for that plugin and none of its own startup messages. Undo the change afterwards.
2. Start with automatic cache download on and no matching cache. The cache downloads and loads, and `ArkApi/Cache/generations` holds one folder.

## Testing

The unpacking code was compiled on Linux with minizip and small stand-ins for the Windows calls, before and after the change, and run on 16 archives: valid, incomplete, damaged, with unexpected or duplicate entries, and not an archive at all. Both versions accepted and rejected the same ones. With an exception injected at each of the 14 points where the test could cause one, the old code left the temporary folder behind every time, and the new code left nothing.

Not run yet: a Visual Studio build and a server start with these changes.
