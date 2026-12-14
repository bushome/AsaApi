# Script struct lookups cached per type

**Category:** performance · **Affects:** plugins that look up `UScriptStruct`s by type

**Author:** Fonzie584

## Change

The lookup of a type's script struct is done once per type and cached, instead of on every call.

## Compatibility

No change for plugins.

Also merged into upstream AsaApi after 2.11.

## How to verify it yourself

No separate check: the cached lookup returns the same struct as before, only once per type. Verified by reading the code; part of every build of this fork.

## Testing

Part of every build of this fork; no separate test. See [TESTING.md](../../TESTING.md#fixes).
