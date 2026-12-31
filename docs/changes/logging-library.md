# Logging backend and plugin compatibility

The core DLL uses spdlog 1.17.0 with external fmt 12.2.1. The vcpkg manifest builds both statically into the DLL. The plugin SDK still includes the v3.3 headers in `Core/Public/Logger`.

An existing plugin formats its own message and calls the sink from `GetLogSinks()`. One source file uses the original sink and message declarations to forward the finished bytes, severity and flush calls to the shared writer. `AsaApi.def` preserves the v3.3 import name. The adapter reads the legacy fmt buffer without compiling the old fmt implementation.

The writer keeps the per-plugin console and file sink filters, `AsyncConsoleLog`, the console queue limit and drop warning, `StaticLogPath`, and the dated default file name. File writes and flushes stay on the caller's thread. The file rotates at 1 MB with five backups, and a failed rotation leaves the active log intact for the next attempt.

The post-link check compares the export names with the published v3.3 DLL. The [legacy logging probe](../../tests/LegacyLogging/README.md) uses the original SDK and import library and compares the file output of both DLLs. Compatibility with the installed plugin set and performance are verified separately on the test server.
