# CrashProbe (ASA) - test servers only

A test-only plugin with deliberate fatal crash commands and nonfatal exception/HTTP checks. Fatal commands check what AsaApi writes to
`ShooterGame\Binaries\Win64\logs\AsaApiCrashContext.log`. Used for crash diagnostics.

Build `AsaApi.sln` (Release | x64) first, then build `CrashProbe.sln` (Release | x64) from this folder. The probe uses the existing import library in `out_lib\AsaApi.lib` without rebuilding the API DLL. Set `CrashProbeAsaApiDir` to use another checkout. If explicitly desired, `CrashProbeBuildAsaApi=true` opts into the nested API build. Copy `out\CrashProbe\` to `ArkApi\Plugins\` on a test
server. It does no test work until you send one of its RCON commands. **Never install it on a live server.**

```
CrashProbe.Crash command   crash inside the RCON command itself
CrashProbe.Crash hook      crash inside its AGameState.DefaultTimer() hook within the next second
```

## Checks

| Command | `AsaApiCrashContext.log` gets an entry with |
|---|---|
| `CrashProbe.Crash command` | `Active RCON command plugin=CrashProbe base=0x... callback=CrashProbe.Crash`, `Exception code=0xc0000005`, and stack frames in CrashProbe's image |
| `CrashProbe.Crash hook` | `Exception code=0xc0000005` and a stack frame labelled `registered detour plugin=CrashProbe target=AGameState.DefaultTimer()` |

Each time, the engine's own crash handling still runs afterwards as it would without AsaApi (crash report, minidump,
restart by your server manager). With `"CrashDiagnostics": false` in AsaApi's config.json, no entry is written.

## Nonfatal 3.0 regression checks

These commands deliberately throw C++ exceptions but do not intentionally crash the server:

```
CrashProbe.Throw standard
CrashProbe.Ping
CrashProbe.Throw unknown
CrashProbe.Ping
CrashProbe.Throw timer
CrashProbe.Ping
```

The throwing RCON requests may time out (the guard logs the exception rather than sending a reply). Look for the standard or unknown exception and the plugin/command name in `ArkApi.log`. The timer throws only once; wait at least one second before the last ping. Each ping must reply `CrashProbe alive` and other plugins must continue functioning.

### HTTP worker cap and idle retirement

1. On the **test server host**, run `python tests/CrashProbe/HttpFixture.py` from the repository root. It listens only on 127.0.0.1:18765, delays each response by half a second, then reports total completed and peak concurrent requests. Stop with Ctrl+C.
2. Set `"MaxRequestThreads": 2` under AsaApi's `settings`, restart the test server, and note process thread/handle counts once it is idle.
3. Send `CrashProbe.Http ok`. The fixture should complete 12 requests with peak concurrency **at most 2**, and ArkApi.log should show each of the 12 numbered callbacks with `success=true`. During the burst, send `CrashProbe.Ping` to verify the game thread remains responsive.
4. Send `CrashProbe.Http fail`. The fixture returns HTTP 503. Verify all 12 numbered callbacks report `success=false`; the server continues responding.
5. Wait at least 35 seconds after the final request. Observe the HTTP workers retiring in Process Lasso or in a process thread snapshot (other game/plugin activity can affect total counts). Repeat the successful burst and verify no steady increase in threads/handles or missing completions. Stop the local fixture.
6. Restore your normal request configuration and restart before other testing. Also verify an existing plugin's normal HTTPS webhook with your chosen `VerifyHttpsCertificates` setting.

Remove the probe when you're done. The `out` folder is generated locally; rebuild it for this API rather than reusing a previously built probe DLL.
