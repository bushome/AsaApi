# A default messaging manager is always available

**Category:** bug fix · **Affects:** server owners using `DefaultMessaging`, plugins that send messages early

## Problem

The messaging manager lookup used the `"Default"` entry without checking that it existed, and the requirements check could remove that entry:

- With `"DefaultMessaging": "AsaApiUtilsMod"` and the mod not installed, the log said "Falling back to default messaging system", but the default entry itself was removed. The next message from any plugin without its own manager then crashed the server, typically when a player joined.
- A plugin that sent a message before `InitGame` hit the same lookup, because the default manager was only registered when the world was set.

## Change

A default manager that fails its requirements is replaced with the plain `MessagingManager` instead of being removed, and the lookup returns a plain manager when no default is registered yet.

## Compatibility

No change for plugins or configs.

Also merged into upstream AsaApi after 2.11.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

1. In the API's `config.json`, set `"DefaultMessaging": "AsaApiUtilsMod"` under `settings`, and make sure the AsaApiUtils mod is **not** in the server's mod list.
2. Load any plugin that sends chat messages through the API without its own messaging manager (most plugins do).
3. Start the server and join with a player.
4. **Stock:** the log says "Falling back to default messaging system", then the server crashes when the first message is sent (usually on join).
5. **Fork:** the player joins and messages arrive.

## Testing

`"DefaultMessaging": "AsaApiUtilsMod"` without the mod installed, then a player joins: the stock DLL crashed, this fork lets the player join and keeps running. See [TESTING.md](../../TESTING.md#fixes).
