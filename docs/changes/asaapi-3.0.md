# AsaApi 3.0 — independent maintenance milestone

**Status: [AsaApi 3.0 published](https://github.com/bushome/AsaApi/releases/tag/v3.0).** The preceding release is [2.11-bb.2](https://github.com/bushome/AsaApi/releases/tag/v2.11-bb.2). The verified release package is from [workflow #10](https://github.com/bushome/AsaApi/actions/runs/50202181928), built against source commit `a2ac85f1f9ea729ac6753ca96e5a1a57d2fc2578`.

The 3.0 designation consolidates the independently maintained fork's changes, including work released before 3.0. The numeric API compatibility version stays **2.11**; no change to the plugin-facing minimum-version contract is implied by this release label. Existing ABI and header caveats remain applicable.

## Cumulative improvements

- Safer RCON arguments, configuration parsing, default messaging, timer cancellation and plugin reload/unload paths.
- Faster offsets/cache verification and field lookups, cached script-struct lookup, asynchronous console output; measured results are in [TESTING.md](../../TESTING.md).
- Updated OpenSSL 4.1.1, zlib/classic MiniZip 1.4, Expat 2.11.0, POCO 1.15.4, Detours, nlohmann/json 3.12.0 and Visual Studio 2026 build baseline.
- ASA 101.9 native signature and field-layout fixes, with the SDK/cache compatibility caveats documented in [this change page](asa-101-compat.md).

## Changes since 2.11-bb.2

### C++ exception containment

Chat, console and RCON command dispatch; registered tick, timer and chat-message callbacks; and regular timer callbacks catch C++ exceptions so one throwing plugin need not abort the engine's dispatch. The guard reports the exception and responsible callback/module where possible. An already executed or partially executed plugin action is not undone, and an exception caught during RCON dispatch does not automatically produce an RCON reply. This is not a recovery mechanism for access violations or other native faults. It does not guarantee independent exception handling for every callback inside a plugin or inside the HTTP result delivery loop.

### HTTP requests

Asynchronous request threads are reused. Idle workers retire after 30 seconds. `settings.MaxRequestThreads` caps active request workers (positive number; default 0 leaves the pool uncapped, preserving previous concurrency behavior). Requests above a positive cap wait in the queue. `settings.VerifyHttpsCertificates` enables certificate verification for plugin asynchronous requests; the default is false for compatibility. Keep it enabled when plugins and their certificates support verification. Cache-download certificate verification is separate. Unloading a plugin unregisters its outstanding HTTP result callbacks; in-flight network work may finish without invoking the unloaded plugin.

### Crash diagnostics

`settings.CrashDiagnostics` (default true) enables best-effort crash context in `ShooterGame\Binaries\Win64\logs\AsaApiCrashContext.log`. The log records UTC time, process/thread, native exception, stack image addresses/RVAs and, where available, registered hook owner/target or active command/callback. It is supplemental to the game's native crash reporting. In a real ASA 102.6 login crash reported on 17 December 2026, the log named DinoUtilities and PlayerLogin against the HandleNewPlayer hook, helping investigate a Permissions DLL load failure and plugin dependency issue. The report does not prove that a detour owner caused the fault.

The source includes a standalone crash-diagnostics harness and a test-only CrashProbe plugin, which must not be shipped to production. See [CrashProbe instructions](../../tests/CrashProbe/README.md).

## Versioning, packaging and compatibility

- Startup reports `ARK:SA Api V2.11` and `Fork build 3.0`.
- AsaApi.dll product version 3.0 and file version 3.0.0.0 derive from the fork label at build time; the release workflow rejects inconsistent settings.
- The full ASA API ZIP is laid out for Win64 and includes the existing AsaApiLoader 1.1.0, OpenSSL 4.1.x DLLs, and Permissions 2.0 built from its pinned source revision. The loader and Permissions have their own versions.
- Retain existing server/plugin config files and databases; review new settings against the bundled sample. Use the matching game's offsets cache.
- Existing binaries that use changed inline wrappers may still require recompilation; OpenSSL 3.x plugins require their existing OpenSSL 3 DLLs or a rebuild against OpenSSL 4. These are existing compatibility limitations, not new changes from the 3.0 numbering.
- Prior release tags/assets remain unchanged. Tag `v3.0` identifies the validated source commit used by the release workflow; the verified draft assets were published unchanged.

## Release verification

Recorded historical tests are in [TESTING.md](../../TESTING.md). The 17 December real crash context establishes useful hook labels on a running server; the controlled 18 December 3.0 crash additionally established command attribution and native engine crash reporting. Not every synthetic fault path was retested.

- [x] Release/x64 build of AsaApi on the candidate; confirmed DLL versions and server startup version (17 December 2026). The later nested probe build temporarily overwrote the local output; the restored DLL was observed with matching version metadata. The release workflow will build separately from the candidate.
- [x] Booted isolated ASA test server with Permissions 2.0 and ArkShop 2.0, verified login/RCON, expected permission groups, UI purchase/sale with exact point deltas, and kit claim. [Core regression results](../../TESTING.md#asa-core-plugin-regression-on-asaapi-30-18-december-2026-server-log-date).
- [x] Build the updated CrashProbe 1.1. Both RCON exception cases and the one-shot timer exception were contained and logged; every subsequent ping replied `CrashProbe alive`. See the recorded [test results](../../TESTING.md#crashprobe-11-nonfatal-exception-containment-17-december-2026).
- [x] Loopback HTTP tests: cap of two, all 12 successful and all 12 failed callbacks, short-run process thread/handle counts stable through repeated bursts and idle wait. See [HTTP test results](../../TESTING.md#crashprobe-11-http-worker-pool-17-december-2026); individual worker retirement was not directly instrumented.
- [x] Plugin unload/reload, ping and shutdown after HTTP requests: no crash stack or permanent hang; PR #103 regression did not recur. The engine log closed approximately 95 seconds after the shutdown request. [Test details](../../TESTING.md#crashprobe-11-unloadreload-and-shutdown-18-december-2026-server-log-date).
- [x] Compared historical shutdown intervals: eight recent pre-3.0 same-server entries ranged 18.2–78.8 seconds; 3.0 took 95.4 seconds. The cause is not established. [Historical comparison](../../TESTING.md#historical-shutdown-baseline-comparison).
- [x] Ordinary HTTPS POST: PlayerLogin login webhook reached Discord after restart with certificate verification enabled and cap 8. [Result](../../TESTING.md#plugin-https-post-with-certificate-verification-18-december-2026-server-log-date).
- [x] Re-timed a normal shutdown with the GitHub-built package: 97.8 seconds to game-log close. The earlier ~95-second delayed close recurred.
- [x] Controlled old/new same-server comparison: prior DLL also took 99.0 seconds to close its game log, versus 95.4 and 97.8 seconds on 3.0. No 3.0-specific regression was demonstrated. [Comparison](../../TESTING.md#controlled-same-server-prior-api-comparison-18-december-2026-server-log-date).
- [x] Crash diagnostics: controlled RCON access violation produced matching API context and normal engine fatal report on ASA 102.6. The earlier real crash showed third-party hook attribution. [Result](../../TESTING.md#controlled-native-crash-diagnostics-18-december-2026-utc). Remove CrashProbe before release smoke testing.
- [x] [Release workflow #10](https://github.com/bushome/AsaApi/actions/runs/50202181928) succeeded. Draft ZIP SHA-256, archive content, version metadata, boot, login and permission-group lookup verified. [Package smoke results](../../TESTING.md#github-actions-draft-package-smoke-test-18-december-2026-server-log-date).
- [x] All verification criteria for publication completed; source/runtime files match the verified workflow build. The release was published as `v3.0` on the exact built commit on 18 December 2026 at 03:56:57 UTC; later changes are documentation only. The public release ZIP matches the verified draft asset.

