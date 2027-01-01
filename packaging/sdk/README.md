# AsaApi SDK

The SDK includes the public headers, the matching `lib/AsaApi.lib`, and a C++ sample under `examples/SharedLogSample`. The sample requires fork build 3.4 or later because it imports `AsaApiLogMessage`. Plugin manifests continue to use API compatibility `2.11`.

## Build the sample

Use Visual Studio 2026 with the C++ desktop tools, the Windows SDK, and vcpkg MSBuild integration. Open `examples/SharedLogSample/SharedLogSample.vcxproj` and build `Release|x64`, or run this from a Visual Studio Developer PowerShell in the extracted SDK root.

```powershell
msbuild examples\SharedLogSample\SharedLogSample.vcxproj /p:Configuration=Release /p:Platform=x64
```

vcpkg restores fmt 12.2.1 from the sample's pinned manifest. The sample links it statically with `x64-windows-static-md`. Build output goes to `examples/SharedLogSample/out`. On an AsaApi 3.4 test server, put `SharedLogSample.dll` and `PluginInfo.json` in `ArkApi\Plugins\SharedLogSample` and load the plugin to see its initialization line in the shared API log.

## Use the SDK in a plugin

Use `include` and `include/API/UE` as include directories and link `lib/AsaApi.lib`. For direct shared logging, define `ASAAPI_SHARED_LOG_ONLY` across the project, use the sample's vcpkg baseline and fmt override in your manifest, and include `<Logger/SharedLog.h>`. Format the message inside the plugin, then pass the finished UTF-8 text to `WriteSharedLog`. The logging call carries no fmt or spdlog objects across the DLL boundary.
