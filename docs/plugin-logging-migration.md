# Migrate an AsaApi plugin to shared logging

AsaApi 3.4 lets plugins format messages with their own fmt version and send the finished UTF-8 text to the API's shared log. Existing plugin DLLs retain their logging support through the legacy adapter. This guide is for plugin developers rebuilding against the 3.4 SDK.

## Set up the SDK

1. Download `AsaApi-SDK-3.4.zip` from the [3.4 release](https://github.com/bushome/AsaApi/releases/tag/v3.4). Add the extracted `include` and `include/API/UE` directories to your project's include paths and link the matching `lib/AsaApi.lib`. If you use AsaApi as a submodule, pin the `v3.4` tag and use the import library from that release.
2. In your Visual Studio project, add `ASAAPI_SHARED_LOG_ONLY` under **C/C++ → Preprocessor → Preprocessor Definitions** for every configuration that builds the plugin. Use C++20 and `/utf-8`. The define selects modern fmt in SDK headers such as `FString::Format`.
3. Add `fmt` to your `vcpkg.json`. The SDK sample pins fmt `12.2.1` and uses `x64-windows-static-md` to link fmt into the plugin with the dynamic MSVC runtime (`/MD`). Copy the dependency and pin into your existing manifest. Keep your other dependencies and use the SDK sample's baseline if you are creating a new manifest.
4. Remove `<Logger/Logger.h>`, direct `GetLogSinks()` calls, and legacy logging setup from the migrated plugin. Use `<Logger/SharedLog.h>` for shared logging. Apply the define to the entire project, including any precompiled header.

The SDK archive includes a complete Visual Studio project under `examples/SharedLogSample`. The [sample project](../packaging/sdk/SharedLogSample/SharedLogSample.vcxproj) and [pinned manifest](../packaging/sdk/SharedLogSample/vcpkg.json) show the compiler and linker settings. If your project disables vcpkg autolinking, add `fmt.lib` to **Linker → Input → Additional Dependencies**, as the sample does. [vcpkg MSBuild integration](https://learn.microsoft.com/en-us/vcpkg/users/buildsystems/msbuild-integration)

## Replace a log call

An existing call such as `Log::GetLog()->info("Loaded {} entries", count)` becomes a local fmt call followed by `WriteSharedLog`.

```cpp
#include <Logger/SharedLog.h>
#include <fmt/format.h>

bool LogLoadedEntries(int count)
{
    using AsaApi::Logging::SharedLogLevel;
    using AsaApi::Logging::WriteSharedLog;

    const auto message = fmt::format("Loaded {} entries", count);
    return WriteSharedLog(SharedLogLevel::Info, "MyPlugin", message);
}
```

Use `Trace`, `Debug`, `Info`, `Warning`, `Error`, or `Critical` to choose the severity. Pass already formatted text directly to `WriteSharedLog`. For text from an `FString`, use `ToStringUTF8()` to preserve non-ASCII characters. Use a fixed format string such as `"Player said {}"` when accepting player text as an argument. For a trusted format string chosen at runtime, modern fmt provides `fmt::runtime(format_string)`. [fmt API reference](https://fmt.dev/12.0/api/)

AsaApi adds the timestamp, plugin name and level, and copies the text before the call returns. It handles the shared console and file output, rotation and the flush for info and higher severities. `WriteSharedLog` returns `false` for invalid input or a file write or flush failure. The return value does not report delivery by the asynchronous console worker. [Shared logging contract](changes/logging-library.md#shared-log-entry-point)

## Keep spdlog for plugin-owned log files

Shared logging through `WriteSharedLog` needs no spdlog dependency in your plugin. If the plugin also owns a separate log file, it can keep a private spdlog logger for that file. The tested pair is spdlog `1.17.0` with external fmt `12.2.1`. Enable the `fmt` feature on the vcpkg `spdlog` dependency, use the same static triplet, and link the libraries into the plugin. The [LogBenchModern manifest](../tests/LogBenchModern/vcpkg.json) and [project settings](../tests/LogBenchModern/LogBenchModern.vcxproj) show the build with `SPDLOG_FMT_EXTERNAL` and `SPDLOG_COMPILED_LIB`.

Keep plugin-owned sinks and loggers inside the plugin. For an asynchronous logger, finish queued writes and stop its worker during `Plugin_Unload`. AsaApi receives only the severity, plugin name and text for shared messages. With the sample's static linkage, server admins install the plugin DLL without separate fmt or spdlog DLLs.

## Declare and verify runtime support

- Keep `"MinApiVersion": 2.11` in `PluginInfo.json`. This is the plugin-facing compatibility number. In the install instructions and release notes for a plugin that imports `AsaApiLogMessage`, state that it requires **this AsaApi fork, version 3.4 or later**. The manifest's API number does not check for the new export.
- For a build that also needs to load on an older host, resolve `AsaApiLogMessage` by name at runtime and supply a local fallback if it is absent. That build must avoid a static import of the export, including through `WriteSharedLog`. [Runtime lookup example](../tests/LogBench/src/Main.cpp)
- Build `Release|x64` from a clean checkout. Use `dumpbin /imports MyPlugin.dll` to check for the direct AsaApi import, which can appear as ordinal `209`. A migrated build should have no `GetLogSinks` import. If you use the sample's static linkage, check that it has no fmt or spdlog DLL import.
- Start the plugin on a 3.4 test server and check the shared API log for the plugin's name, level and message. Exercise hot reload if your plugin supports it, including its own file logger if it has one.
