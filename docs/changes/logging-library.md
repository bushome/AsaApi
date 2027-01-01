# Logging backend and plugin compatibility

If you are updating a plugin project, start with the [plugin logging migration guide](../plugin-logging-migration.md) for build settings, code examples and runtime requirements.

AsaApi 3.4 uses spdlog 1.17.0 with external fmt 12.2.1. The core vcpkg manifest builds both statically into the DLL. The plugin SDK still includes the v3.3 logging headers in `Core/Public/Logger` and retains API compatibility 2.11.

An existing plugin formats its own message and calls the sink from `GetLogSinks()`. One source file uses the original sink and message declarations to forward the finished bytes, severity and flush calls to the shared writer. `AsaApi.def` preserves the v3.3 import name. The adapter reads the legacy fmt buffer without compiling the old fmt implementation.

## Shared log entry point

Include `Logger/SharedLog.h` and link against the updated `AsaApi.lib`. Format the message with your plugin's preferred library, then pass the resulting text to the API.

```cpp
#include <Logger/SharedLog.h>
#include <fmt/format.h>

using AsaApi::Logging::SharedLogLevel;
using AsaApi::Logging::WriteSharedLog;

const bool logged = WriteSharedLog(SharedLogLevel::Info, "MyPlugin", fmt::format("Loaded {} entries", count));
```

The call goes directly to the API's shared writer and supplies the usual timestamp, plugin name and level. Message bytes are copied before return. The file is flushed for info and higher levels. A successful return means the file write and any required flush succeeded. Console output follows `AsyncConsoleLog` and the existing queue limit.

The underlying C export is `AsaApiLogMessage`. The caller supplies a level from `0` (trace) through `5` (critical), a non-empty UTF-8 plugin name, and UTF-8 message text. Each string is a pointer and byte count, excluding any terminator. Text is used as supplied and AsaApi appends CRLF. An empty message can use a null pointer with a byte count of zero. The export returns `1` on success or `0` on invalid input or file I/O failure.

A plugin that imports this export requires this fork's AsaApi 3.4 or later. The manifest's `MinApiVersion` still uses the API compatibility value `2.11`. A plugin that also supports earlier DLLs can look up `AsaApiLogMessage` by name with `GetProcAddress` and use its own fallback. That build must avoid a static import of the export.

The [SDK sample](../../packaging/sdk/README.md) defines `ASAAPI_SHARED_LOG_ONLY` and uses `x64-windows-static-md` to link fmt from its own pinned vcpkg manifest. fmt remains independent on each side of the text export, so a future core fmt or spdlog upgrade can preserve that export and the legacy adapter while plugins keep their own dependency versions.

## Writer behavior and checks

The writer keeps the per-plugin console and file sink filters, `AsyncConsoleLog`, the console queue limit and drop warning, `StaticLogPath`, and the dated default file name. File writes and flushes stay on the caller's thread. The file rotates at 1 MB with five backups, and a failed rotation leaves the active log intact for the next attempt. New files are created exclusively and written sequentially. When reopening an existing file the writer denies other writers and seeks to the end once, with append mode as a fallback for files that do not permit update access.

The post-link check requires all published v3.3 exports and the one new text export. The [logging probes](../../tests/LegacyLogging/README.md) verify the original SDK's file output and the new entry point's file and console output. Compatibility with the installed plugin set and performance are verified separately on the test server.
