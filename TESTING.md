# Testing and environment

Test procedures, environments, and coverage for the fork. The environment table describes the 2 December 2026 tests. Later results are listed with their build and date.

## How changes are tested

1. **Reproduce first.** A fix for a crash or wrong behaviour is first reproduced on the stock AsaApi 2.11 DLL, then the same steps are run on the fixed build. A finding that could not be reproduced is withdrawn until someone reproduces it.
2. **Test server.** Every build runs on a separate ASA test server before it goes live. The test server runs the live cluster's mod list and the same plugin set as the live maps, plus a few test-only plugins (listed below).
3. **Crash detection.** On this server the game's crash handler exits with code 0 and writes nothing to the Windows event log, even on a real crash. A crash is therefore counted by a new crashstack file, not by the exit code.
4. **Measurements.** Speed claims come from benchmarks (named in each row below), either stand-alone against real data (the server's own offsets cache files) or in game with a test plugin. Each says what it measures.
5. **Live.** After the test server, the build runs on the live cluster.

## Environment

### Game and API

| | Test server | Live cluster |
|---|---|---|
| Game | ARK: Survival Ascended dedicated server, Steam build 27074209 (2 Dec 2026). Earlier tests ran on game builds 97.18 and 97.21, as noted per test. | Same game build |
| API | This fork's build with the async console log, released as `v2.11-bb.2` | `v2.11-bb.1` (Astraeos startup log, 2 Dec 2026: fork build line, 704,620 offsets and 13,056 bitfields loaded, 26 plugins loaded) |
| Loader | AsaApiLoader 1.1.0 (bushome/AsaApiLoader) | |
| Databases | MariaDB 12.3 for Permissions, ArkShop, ArkShopUI cross-map trade and other plugins' data, shared across the cluster | Same |
| VC Redist | v14.52.37029.0 | Same |
| OS ENV | Windows 11 PRO Build 10.0.26300 | Same Host |
| CPU | AMD Ryzen Threadripper 3990X 64-Core Processor | Same Host |
| RAM | DDR4 3200 Samsung M391A4G43AB1-CWE | Same Host |
| MB | Asus Rog Zenith II Extreme Alpha | Same Host |

### Plugins on the live maps (reference map Astraeos, 2 December 2026)

Versions are the plugins' own `PluginInfo.json` versions. "Ours" means the source is in a public repo under github.com/bushome; the rest are third-party plugins, run as released by their authors and built against older API headers, which is part of what the tests check.

| Plugin | Version | Source |
|---|---|---|
| ArkShop | 1.82 | ours (ASA-Plugins fork) |
| Permissions | 1.21 | ours (ASA-Plugins fork) |
| ArkShopUI | 1.2 | ours |
| CosmeticsDisabler | 0.7 | ours |
| CreatureColors | 1.1 | ours |
| Creature Combat Rewards | 1.1 | ours |
| PlayerLogin | 1.2 | ours |
| PlayerStatPerks | 1.1 | ours |
| Restrictive Building | 1.1 | ours |
| ServerComms | 1.1 | ours |
| ServerPerformance | 1.0 | ours |
| Spawn Control | 1.1 | ours |
| Auto Bases Ascended | 1.61 | third-party |
| Dino Utilities ASA | 1.14 | third-party |
| Items Plus Ascended | 1.68 | third-party |
| KDV_DamageNumbers | 2.7 | third-party |
| KDV_MouseSaver | 1.21 | third-party (development build) |
| Lethal Decay Ascended | 1.32 | third-party |
| Lethal Quests Ascended | 1.54 | third-party |
| Rcon Scheduler Ascended | 1.1 | third-party |
| SR's Native Reusables | 1.9 | third-party |
| SR's Solo Farm | 1.9 | third-party |
| SR's Structure Limits | 2.4 | third-party |
| Tip4Serv | 2.06 | third-party (web store) |
| ArtisServerManagerHelper | 1.38 | third-party (server manager) |
| one in-house plugin in development | 1.0 | ours, not published yet |

The test server runs the same set, without the server-manager helper, plus three test-only plugins: LogBench (the logging benchmark described below), PatrolRepair 1.1 (ours) and an in-house diagnostic plugin.

## What was tested

### Fixes

| Change | Details | How it was tested | Result |
|---|---|---|---|
| `map.setserverid` with a non-numeric argument | [page](docs/changes/rcon-setserverid.md) | Stock DLL, RCON `map.setserverid abc`; then the fixed build | Stock: crash (unhandled C++ exception from `std::stoi` in `SetServerID`). Fixed: RCON reply "Failed to set server id - invalid stoi argument", a warning in the log, server keeps running |
| `SuppressHttpErrors` and `DeleteOldLogs.MaxAge` read from `settings` | [page](docs/changes/config-settings-keys.md) | `MaxAge` 48 with two log files back-dated 30 h and 60 h, boot. `SuppressHttpErrors: true` with a plugin webhook pointed at a host name that doesn't resolve, then a login | Stock deletes both files and logs the HTTP error. Fixed keeps the 30 h file, deletes the 60 h one, and logs no API HTTP error |
| Timer list thread safety, removed timers no longer fire | [page](docs/changes/timer-thread-safety.md) | Regression run with PlayerLogin's timers (self-rescheduling one-shot timers and an unlimited recurring timer, 5-minute interval), unload for an hour, reload. Stand-alone logic test under ThreadSanitizer | Same timing as stock (exact 5-minute spacing, nothing while unloaded, correct first run after reload). The cross-thread race itself is not reproducible on demand; the ThreadSanitizer test is the evidence for it |
| A default messaging manager is always available | [page](docs/changes/default-messaging-manager.md) | `"DefaultMessaging": "AsaApiUtilsMod"` without that mod installed, then a player joins | Stock: crash on join. Fixed: join works, server keeps running |
| HTTP request threads catch every exception type | [page](docs/changes/http-request-exceptions.md) | Plugin webhook to a real Discord webhook, and to a host that doesn't resolve | Both handled normally. The failure it guards against (a non-Poco exception on a request thread) was not provoked |
| `FNPCSpawnEntry::EscortClass` | [page](docs/changes/header-fixes.md) | Plugin builds against the 304-byte UE 5.8 struct | AsaApi and every plugin listed here build with it |
| `BoolIdentityConcept` under `/Zc:__cplusplus` | [page](docs/changes/header-fixes.md) | Compile-time header fix | AsaApi and every plugin listed here build with it |
| Script struct lookups cached per type (by Fonzie584) | [page](docs/changes/script-struct-cache.md) | Runs as part of every build since 11 Nov | No separate test |

### Config, cache and timers

| Change | How it was tested | Result |
|---|---|---|
| `config.json` read once, never fatal | Stock vs fixed with a deleted comma, `{ }` (no `settings`), the file renamed, and the real file (game build 97.21) | Stock: the loader aborts (`Critical Loading Error!`) in all three broken cases, nothing in the API log. Fixed: the server boots and logs the cause, down to line and column for a syntax error. The real file behaves as before |
| Offsets cache parsed once | Boot with the cache present, and boot with the cache folder removed (download path), game build 97.21 | Both paths load 704,423 offsets and 13,055 bitfields. Stand-alone benchmark on the real 97.21 cache files: about 1.32 s to 0.34 s for the verify-and-load sequence, same content (checksum over every key and value), same results on nine invalid files |
| One hash lookup per offset and bitfield access | Regression boot with the combined build. Stand-alone benchmark: the real 97.21 offset keys, 20 million lookups, MSVC's hash function | About 330 ns to 170 ns per lookup |
| vcpkg baseline (POCO 1.15.4, minizip 1.3.2, fmt 12.2.1, zlib 1.3.2) and own wide-path minizip callbacks | Cache folder deleted, boot (download and unzip), join, plugin HTTPS webhook | All passed, no HTTP or certificate warnings |
| OpenSSL 4.1.0 | DLL version string; boot; cache download over HTTPS with verification; Discord webhook on join | `OpenSSL 4.1.0 23 Oct 2026` embedded; all passed |
| Async recurring timers stop on unload | Stand-alone logic test under ThreadSanitizer (cancel, timeout, release before done, self-unload, counted timers, exceptions); boot and runtime regression; `plugins.unload ArkShop` / `plugins.load ArkShop` | All passed. No plugin on this cluster uses async timers, so the stop and timeout paths were not exercised in game |
| Build warnings, nlohmann/json 3.12.0 | Clean build; the full plugin set rebuilt and run | All 28 plugins of the test server at the time loaded, including third-party plugins built against the old headers; shop buy, sell and redeem, and a Tip4serv store order worked |

### Async console log

Released as `v2.11-bb.2`. Details: [Console log lines written on a background thread](docs/changes/async-console-log.md).

Measured with LogBench (below) on the test server, before and after, with the **same unchanged plugin binary**. 12 runs per build, covering `-oldconsole` and separate windows, console visible and minimized, 1,500 lines per run.

| Default plugin logger, per line | Before | After |
|---|---|---|
| Average | 138–304 µs | 7–20 µs |
| 1 in 100 lines | 0.27–5.0 ms | 12–52 µs |
| Worst single line | 0.8–42.3 ms | 34–126 µs |
| Console write alone (median) | 91–126 µs | 1.0–1.8 µs |

Also checked: console output normal and in colour, the API log complete (every benchmark line present), clean shutdown.

### Fork releases

- **v2.11-bb.1:** the CI-built zip was booted on the test server through the loader and reached `InitGame` with all 27 plugins of the test server at the time loaded, including Permissions 1.21 and ArkShop 1.82, and the cache verified. It runs on the live cluster.
- **v2.11-bb.2:** the async console change above, on top of bb.1.

## LogBench (logging benchmark)

A small test plugin, not published. `LogBench.Run [lines] [rounds]` over RCON writes the same ~100-character line through six loggers on the game thread and times every call with the high-resolution counter:

- **null:** formatting only.
- **console:** the API's console sink.
- **file:** the API's log file, without flushing.
- **file+flush:** the log file, flushed after every line.
- **plugin:** exactly what `Log::GetLog()` gives every plugin.
- **async:** spdlog 0.16's async logger on the same sinks.

It reports median, p95, p99, maximum and mean per line, and whether a console window is attached.

## Not covered

- The timer race and the async-timer stop and timeout paths in game; the stand-alone ThreadSanitizer tests cover them.
- A non-Poco exception on an HTTP request thread.
- Non-ASCII install paths (this server uses ASCII paths). The cache archive is still opened through wide-path callbacks.
- Plugins outside this cluster's set.

## ASA 101.x compatibility

The 101.9, 101.22 and 101.26 test caches each met all 52,746 lookups required by the corrected headers. Dedicated test-server boots on 101.22 and 101.26 matched 58,325 and 58,326 reflected member offsets respectively, with zero differences in those checks. Builds and method: [ASA 101.9 native signatures and field layouts](docs/changes/asa-101-compat.md).

## Async timer unload follow-up

The dedicated timer build was tested separately for normal unload, a blocked callback, hot reload and failed initialization. The integrated fork revision compiled the affected sources with MSVC v145 and passed ten timer fixture runs, including late timer registration and a callback unloading its own plugin. Details: [Async recurring timers stop when their plugin unloads](docs/changes/async-timers-on-unload.md). The combined build with the updated dependencies still needs a Release x64 build and server verification.

## AsaApi 3.0 candidate verification

On 17 December 2026 a running ASA 102.6 server emitted a real login crash context report (native exception 0xc06d007e). It included registered DinoUtilities, PlayerLogin and other login detours, with their targets and module-relative frame addresses. The subsequent investigation found a Permissions DLL load failure (error 127); installing the correct ASA Permissions DLL restored loading and the login test. This demonstrates useful crash reporting; it does not constitute a full 3.0 release build or synthetic probe run.

The 3.0 fork label keeps the numeric API compatibility value at 2.11. On 17 December the Release/x64 candidate built successfully (DLL product version 3.0, file version 3.0.0.0); the server startup version matched. CrashProbe 1.1 was subsequently built using the existing SDK import library. A toolchain internal linker failure during an unwanted nested API rebuild temporarily left the local API output incomplete. CrashProbe was changed to use the prebuilt import library; the local AsaApi.dll was subsequently observed restored (product version 3.0, file version 3.0.0.0, size 7,441,408 bytes). The release workflow still needs to build and validate the source-matched package. The HTTP concurrency and short-run resource checks below passed. Historical shutdown intervals were compared below. Ordinary HTTPS request passed as recorded below. Core plugin regression passed as recorded below. Draft-release package verification, boot/login, repeat shutdown and controlled old/new same-server comparison are complete; the comparison did not demonstrate a 3.0 shutdown regression. Follow the [3.0 release checklist](docs/changes/asaapi-3.0.md) and [test-only CrashProbe instructions](tests/CrashProbe/README.md).

### CrashProbe 1.1: nonfatal exception containment (17 December 2026)

| Server log time | Test | Observed result |
|---|---|---|
| 23:27 | `CrashProbe.Throw standard` | RCON command `CrashProbe.Throw` from CrashProbe.dll logged `CrashProbe requested standard exception`. Subsequent `CrashProbe.Ping` replied `CrashProbe alive`. |
| 23:29 | `CrashProbe.Throw unknown` | RCON command `CrashProbe.Throw` from CrashProbe.dll logged an unknown exception. Subsequent ping replied `CrashProbe alive`. |
| 23:31 | `CrashProbe.Throw timer` | RCON replied `One-shot timer exception armed.`; timer callback `CrashProbe.ThrowTimer` from CrashProbe.dll logged `CrashProbe requested timer exception`. Subsequent ping replied `CrashProbe alive`. |

All three exception cases passed: the two RCON exceptions and one-shot timer exception were contained and logged, and normal RCON dispatch continued after each. Times are as shown in the supplied server logs.

### CrashProbe 1.1: HTTP worker pool (17 December 2026)

The isolated server was restarted with `settings.MaxRequestThreads=2` and the loopback HTTP fixture running on the server host. The fixture independently reported peak concurrent requests and completed counts.

| Test | Observed result |
|---|---|
| `CrashProbe.Http ok` at 23:55 | 12 HTTP 200 responses, completed=12, active=0, peak=2. Every numbered callback 1–12 appeared exactly once with `success=true`, result `probe ok`. |
| `CrashProbe.Http fail` at 23:56 | 12 HTTP 503 responses, cumulative completed=24, active=0, peak=2. Every numbered callback 1–12 appeared exactly once with `success=false`, result `503 Service Unavailable`. |
| Three additional consecutive successful-request bursts | Process Lasso measurements around 248 threads and 1767 handles before the bursts; 248 threads and 1772 handles afterward, then handles fell to 1763 after waiting. |

The two-request concurrency limit and success/failure callback delivery passed. The repeat-burst and post-idle process measurements did not show sustained thread or handle accumulation. These are aggregate process measurements, not an instrumented count of individual HTTP workers or proof against a longer-running resource leak. Individual repeated-burst callback logs were not supplied; the first success and failure batches had complete callback evidence.

### CrashProbe 1.1: unload/reload and shutdown (18 December 2026, server log date)

After the capped HTTP request tests, `plugins.unload CrashProbe` and `plugins.load CrashProbe` each reported success; `CrashProbe.Ping` replied `CrashProbe alive`. RCON `DoExit` closed the process without a crash stack or permanent hang.

- 00:16:24.831 — engine reported `Closing by request` and closed the cluster-folder mutex.
- 00:16:26.036–00:16:26.038 — Simple Trade reacted to the server save event and reported successful settings, market and rule file saves.
- 00:18:00.260 — engine reported that its log file closed, 95.429 seconds after the shutdown request.

The specific reproduced null-dereference regression ([PR #103](https://github.com/ArkServerApi/AsaApi/pull/103)) did not recur after unload/reload and HTTP use. The shutdown was slow; the timestamps place most of the observed interval before the engine log closed, not necessarily in the API's static destructor. The cause of that delay is unverified. A comparable shutdown against the previously released API or a known baseline is needed before attributing it to the 3.0 changes.

### Historical shutdown baseline comparison

The maintainer extracted `Closing by request` to `Log file closed` intervals from retained game logs on both test servers. The older-API Test Server 2 closed in 29.5 seconds on 18 December; its 47 recorded intervals span 20.8–133.2 seconds (median 52.9 seconds). That is context only, not a controlled comparison to the 3.0 server.

For the server used in the 3.0 regression, the eight recent pre-3.0 shutdown entries (29 November–15 December) were 33.3, 33.0, 18.2, 18.2, 29.1, 32.0, 26.6 and 78.8 seconds. Range 18.2–78.8 seconds, median 30.55 seconds. The candidate shutdown was 95.4 seconds, 16.6 seconds slower than the longest recent preceding entry. Older backup log filenames, timestamps and durations from 23 November and earlier appear identically on both servers; exclude those from the same-server comparison because their independent provenance is not established.

The shutdown was slower than the recent same-server baseline, but substantial variation already existed before 3.0. No crash occurred, and one clean delayed exit cannot establish a regression caused by the API. Re-time a normal shutdown during final release smoke testing (without the synthetic request burst); a repeatable materially prolonged shutdown warrants an A/B comparison on the same server with the preceding API and the same map/config/plugin workload.

### Plugin HTTPS POST with certificate verification (18 December 2026, server log date)

After restarting the isolated 3.0 test server with `settings.VerifyHttpsCertificates=true` and `settings.MaxRequestThreads=8`, a normal player login produced the expected PlayerLogin Discord webhook message (event time 00:55:31, server timestamp). The maintainer confirmed receipt on Discord. PlayerLogin's ASA implementation (`ASA/src/Discord.h`) uses `API::Requests::Get().CreatePostRequest`, so this exercise covers a real plugin request through the changed API request path, not only the loopback fixture.

Result: successful player login and HTTPS POST with certificate verification enabled. This is a positive-path check against a real HTTPS service; certificate rejection against an intentionally invalid certificate was not tested. No account identifiers or webhook credentials are retained here.

### ASA core plugin regression on AsaApi 3.0 (18 December 2026, server log date)

Permissions 2.0 and ArkShop 2.0 were running on the isolated test server with AsaApi 3.0. A normal login and the PlayerLogin webhook succeeded; RCON continued functioning during earlier CrashProbe checks.

| Check | Observed result |
|---|---|
| Permissions `/groups` | Returned Default, PatronT1, Admins. |
| ArkShop / ArkShopUI point balance | Points were displayed in the enabled shop UI (the chat `/points` command was not used as a balance check). |
| Purchase | Bought one copper bar priced at one point. Balance decreased by exactly one. |
| Sale | Sold one copper bar for one point. Balance increased by exactly one, reversing the purchase's point delta. |
| Kit claim | Maintainer confirmed normal claim worked through the UI. |

Result: group lookup, ordinary shop purchase/sale, point accounting and kit redemption passed with the current API build and existing UI integration. This is a compatibility smoke check; the detailed plugin failure-path and database regression results are maintained separately in [ASA-Plugins TESTING.md](https://github.com/bushome/ASA-Plugins/blob/master/TESTING.md).

### Controlled native crash diagnostics (18 December 2026 UTC)

On ASA 102.6 (CL 880431), Dragontopia test server, the maintainer deliberately executed `CrashProbe.Crash command` after completing the nonfatal and core plugin tests.

- At 01:18:17 UTC, `AsaApiCrashContext.log` appended a new report identifying `Active RCON command plugin=CrashProbe ... callback=CrashProbe.Crash`, native exception `0xc0000005`, image/RVA stack frames and the registered AsaApi detour for `RCONClientConnection.ProcessRCONPacket(RCONPacket&,UWorld*)`.
- The engine independently produced its normal fatal error report: `EXCEPTION_ACCESS_VIOLATION writing address 0x0000000000000000`. The fault and stack matched the API report, with symbolized CrashProbe `WriteThroughNull`, `Crash`, AsaApi `Commands::Guarded`, `CheckCommands` and the RCON processing hook.

Result: PASS. The controlled native fault was not mistaken for a recoverable C++ exception; the supplemental API context was written, and the engine's crash reporting still ran. The earlier real login crash independently demonstrated third-party registered-detour attribution. This does not claim that every possible exception or the separately documented synthetic hook/disabled-diagnostics paths was retested in this server session. Remove CrashProbe before the final release package smoke test.

### GitHub Actions draft package smoke test (18 December 2026, server log date)

[Release workflow run #10](https://github.com/bushome/AsaApi/actions/runs/50202181928) succeeded against candidate commit `a2ac85f1f9ea729ac6753ca96e5a1a57d2fc2578`. The 29,745,844-byte `AsaApi-3.0.zip` draft asset SHA-256 was verified locally against GitHub: `6848790826f384bdd3076ebf550f26c3fc5549eef0f18edbcf3f0ecf9d935315`. Verified archive layout, DLLs and configs, AsaApi product/file versions 3.0/3.0.0.0, bundled Permissions 2.0/2.0.0.0 and its 2.0 manifest, loader, both OpenSSL 4 DLLs, and exclusion of CrashProbe. No release tag was moved or published.

The maintainer deployed the GitHub-generated package to the isolated server, booted it, logged in successfully and confirmed `/groups` returned the expected membership. Normal shutdown (no synthetic HTTP burst in this run) produced:

- 02:54:04.739 — closing by request.
- 02:54:06.136–02:54:06.148 — Simple Trade save events completed.
- 02:55:42.545 — game log closed (97.806 seconds after the request).

Package integrity, boot and login/group lookup checks passed. The second shutdown was 2.377 seconds longer than the locally built 3.0 test's 95.429-second interval and 19.0 seconds above the eight recent historic same-server entries' longest interval (78.8 seconds). This is a repeat of the prolonged close interval, not an established API-caused regression. A controlled A/B with the previous known-good API on the same test server, preserving map, config and plugins, is now warranted before release publication. The engine log closure is the timing endpoint; this test did not instrument DLL detach or individual shutdown stages.

### Controlled same-server prior-API comparison (18 December 2026, server log date)

After the two 3.0 runs, the maintainer restored the older working AsaApi DLL from Test Server 2 to the same isolated 3.0 test server, leaving its map, plugins and configuration in place. A screenshot corroborated the older DLL occupying the active filename and the newer DLL retained under a different filename. The exact older fork build string was not captured in the supplied output.

- 03:49:39.630 — closing by request.
- 03:49:41.143–03:49:41.159 — Simple Trade save operations completed.
- 03:51:18.588 — game log closed, 98.958 seconds after the request.

| Build on this test server | Request-to-game-log-close interval |
|---|---:|
| Local 3.0 candidate | 95.429 s |
| GitHub-built 3.0 draft | 97.806 s |
| Prior working API DLL | 98.958 s |

The prior API reproduced the approximately 95–99-second close interval without the 3.0 changes. No 3.0-specific shutdown regression is demonstrated by these tests; the exact cause of the underlying game/server shutdown interval remains uninstrumented. The verification concern is cleared for this release, not a general guarantee about every shutdown workload.

Release candidate verification is complete. The GitHub-built package remains the verified asset from workflow #10 and its exact tested source commit `a2ac85f1f9ea729ac6753ca96e5a1a57d2fc2578`; subsequent commits contain only test and release documentation. Restore the 3.0 DLL after the A/B comparison.

### Release publication (18 December 2026 UTC)

[AsaApi 3.0](https://github.com/bushome/AsaApi/releases/tag/v3.0) was published at 03:56:57 UTC (17 December 2026, 22:56:57 Eastern). The public `v3.0` tag resolves to tested source commit `a2ac85f1f9ea729ac6753ca96e5a1a57d2fc2578`. The public `AsaApi-3.0.zip` is 29,745,844 bytes and has the same GitHub-reported SHA-256 (`6848790826f384bdd3076ebf550f26c3fc5549eef0f18edbcf3f0ecf9d935315`) as the verified draft; the `AsaApi.lib` and `Version.dll` assets are unchanged. The published package is the one tested above, not a subsequent rebuild. The [release notes](https://discord.com/channels/1563712290304426156/1582852009495756920/1583333467574501496) and [change record](https://discord.com/channels/1563712290304426156/1582274699306598450/1583333621043822592) were posted to the Fire Fly Gaming Solutions Discord.

## AsaApi 3.2 (21–22 December 2026)

Test server with ASA 103.5 (Steam build 27513674) and its usual plugins. Local build of the release branch.

| Check | Result |
|---|---|
| Hook chain: remove and add hooks on a shared function with [HookChainProbe](tests/HookChainProbe/README.md) | Passed: the other hooks kept counting ([page](docs/changes/hook-chain-and-unload.md#testing)). Run on the hook changes before the HTTP changes were added |
| Automatic reload of a plugin whose hook is running | Refused with one warning, no world save, the plugin kept working. Same build as above |
| Boot on 3.2 | `Fork build 3.2`, all plugins loaded, 58,336 cache entries checked against the engine with no differences |
| Player login, permission groups and stat perks, buying and selling in the shop | Worked |
| Unload and load the probe with a player online and using the shop | Worked, no crash |
| Adding hooks without pausing other threads, on Linux with Windows and Detours stand-ins | 37 checks passed ([page](docs/changes/hook-chain-and-unload.md#testing)). Written after the other server runs in this table |
| The same change on the test server | Booted on 3.2 with no `Hook failed for` lines, the probe unloaded and loaded again with the server running, bought and sold in the shop |
| HTTPS webhook from PlayerLogin | Delivered |
| Internet outage of about two hours | Requests failed cleanly, the server kept running |
| Request code against a server that cuts connections, on Linux with Windows stand-ins | 126 checks passed ([page](docs/changes/http-responses-and-callbacks.md#testing)) |

Not run: an unload refused over RCON or the console.

### Release publication (22 December 2026)

[AsaApi 3.2](https://github.com/bushome/AsaApi/releases/tag/v3.2) was built by GitHub Actions from `e1688e8b5b2134e835d6a158e4c1287dc07914b0`. Before publishing, the package contents were checked, its `AsaApi.dll` was found to export the same 205 functions as the tested local build, and it was booted on the test server. The public files are the ones checked:

| File | SHA-256 |
|---|---|
| `AsaApi-3.2.zip` | `b718a005437c73169991627d74f1d4c6b4eec318aa33b73ababe1e84d2ce0b54` |
| `AsaApi.lib` | `c80e6b2aeb826f4b14d032a797c4f7bff246a543a11e1f62e118e17f0e1a9b1c` |
| `Version.dll` | `475329f68e17d683e7659932253eef0caf6e8f93ac995d02a47e8ec2413f278f` |

The `v3.2` tag was first created on `18addaa` by mistake, the commit before the last hook change, and was moved to the built commit within minutes of publishing.
