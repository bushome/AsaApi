# LogBenchModern

LogBenchModern measures the cost on the calling thread of logging from a plugin built with fmt 12.2.1 and spdlog 1.17.0. Both libraries are statically linked into the plugin. The SDK's `ASAAPI_SHARED_LOG_ONLY` definition lets modern plugins include the game and command headers with current fmt and use `Logger/SharedLog.h` for logging.

Build `LogBenchModern.sln` for Release x64 with Visual Studio 2026 and vcpkg. Use the current AsaApi headers and an import library that exports `AsaApiLogMessage`. The project defaults to the checkout's `out_lib\AsaApi.lib`. For a separately staged candidate, set the MSBuild property `AsaApiImportLibrary` to the matching library.

On the test server running the modern AsaApi candidate, copy `out\LogBenchModern\` into `ArkApi\Plugins\`. For a running server, send `plugins.load LogBenchModern` over RCON after copying the folder. For subsequent updates to the loaded plugin, put `out\LogBenchModern.dll.arkapi` in its plugin folder to trigger the normal API reload. `MinApiVersion` uses the API compatibility version (`2.11`). The plugin also requires the `AsaApiLogMessage` export. Use the [legacy LogBench](../LogBench/README.md) to measure published v3.3.

```text
LogBenchModern.Run 500 1
LogBenchModern.Run 1500 3
LogBenchModern.Run 5000 2
```

The default is 500 lines and 3 rounds. Each run accepts 1–5000 lines and 1–10 rounds, up to 10000 measured calls per path. Capture the full RCON reply, including dependency versions, console state, stdout type, and round totals.

| Row | Timed work |
| --- | --- |
| `null` | Modern spdlog logger and fmt formatting with a discard sink. |
| `direct` | Modern spdlog logger and fmt formatting, then `AsaApiLogMessage` through a callback sink. |
| `text` | `AsaApiLogMessage` with the same text formatted before timing. |

The two shared paths alternate call order and write the same info payload under the same plugin name. The API flushes the file on each shared write and applies its configured console policy. Each path gets 20 untimed warm-up calls. Per-round totals sum the measured calls. Writing both paths can rotate the server's shared API log.

Use `LogBench.Run compare` on the same modern API to compare the legacy adapter with the preformatted direct call in one table. Use the same original LogBench DLL and six-row workload on both API builds for the v3.3 performance comparison.
