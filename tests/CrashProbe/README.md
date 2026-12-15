# CrashProbe (ASA) - test servers only

A small plugin that crashes the server when asked, so you can check what AsaApi writes to
`ShooterGame\Binaries\Win64\logs\AsaApiCrashContext.log`. Used for crash diagnostics.

Build `CrashProbe.sln` (Release | x64) from this folder; it builds this repository's AsaApi first and links its import
library (set `CrashProbeAsaApiDir` to use another checkout). Copy `out\CrashProbe\` to `ArkApi\Plugins\` on a test
server. It does nothing until you send one of its RCON commands.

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

Remove the probe when you're done.
