# HookChainProbe (ASA) - test servers only

Puts three hooks (A, B, C) on one engine function, `AGameState.DefaultTimer()`, which the server calls about once a
second. Each hook counts its calls and passes the call on, so a hook that stops being reached, or a chain that is cut
off below it, shows up as a count of zero. Used for the hook chain change.

Build `HookChainProbe.sln` (Release | x64) from this folder; it builds this repository's AsaApi first and links its
import library (set `HookChainProbeAsaApiDir` to use another checkout). Copy `out\HookChainProbe\` to
`ArkApi\Plugins\` on a test server. All three hooks are added when it loads.

RCON commands (each reply is also written to the log):

```
HookChainProbe status         each hook's state and its calls since the last status
HookChainProbe remove A|B|C   remove one hook
HookChainProbe add A|B|C      add it back (it then runs first)
```

## Checks

Wait about 10 seconds between commands, so every hook that's on should show roughly 10 calls.

| Steps | Expected |
|---|---|
| `status` twice | A, B and C on, each with about the same count |
| `remove B`, wait, `status` | B off with 0 calls; A and C still counting the same as each other |
| `add B`, wait, `status` | all three counting again |
| `remove C` (the oldest), then `remove A` (the newest), wait, `status` | B alone still counting |
| `add A`, `add C`, wait, `status` | all three counting |
| `plugins.unload HookChainProbe`, then `plugins.load HookChainProbe`, wait, `status` | all three counting; no crash, and other plugins' hooks keep working (e.g. ArkShop and Permissions on a player login) |

The probe also checks that a plugin isn't freed while one of its hooks is running, because the automatic reload check runs
from the function it hooks. Without that check the server can crash here, so only try it on a build that has it:

| Steps | Expected |
|---|---|
| `"AutomaticPluginReloading": true` under `settings` in AsaApi's config.json, restart, then copy `HookChainProbe.dll` in its plugin folder to `HookChainProbe.dll.ArkApi` | one warning that it can't be reloaded automatically, no world save, no crash; `status` still shows all three counting |
| `plugins.unload HookChainProbe` over RCON | unloads normally |

With `"ExtendedDebug": true` in AsaApi's config.json, each add and remove also logs the full chain for the function,
newest first.

Remove the probe when you're done.
