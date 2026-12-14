# One hash lookup per offset and bitfield access

**Category:** performance · **Affects:** every plugin field access and native call

## Problem

Every plugin field accessor (`GetNativeField`, `GetNativePointerField`), every `NativeCall` and every bitfield accessor ends in an offsets table lookup. Each lookup checked `contains(name)` and then read `[name]`, hashing the name twice. Names average about 80 characters, and MSVC's string hash runs over every byte, so the hash is most of the cost of a lookup.

## Change

`find()` once, and the value is read through the iterator.

## Compatibility

Behaviour is unchanged, including the missing-symbol path (which throws, or returns `nullptr` with `HooksDoNotThrow`). No exported signature changes.

## How to verify it yourself

A single lookup takes nanoseconds, so this isn't visible in game. The numbers came from a stand-alone benchmark over the real offset keys of a cache. That benchmark will be added to `tests/`, reading your own server's cache files, and linked here.

You can confirm the behaviour is unchanged: a plugin that uses a name missing from the cache still gets the same missing-symbol error (or `nullptr` with `HooksDoNotThrow`).

## Testing

Stand-alone benchmark on the real offset keys of a current game build, 300 keys, 20 million lookups, with a hash identical to MSVC's: about 330 ns per lookup before, 170 ns after, roughly 150 ns saved per field access or native call. See [TESTING.md](../../TESTING.md#config-cache-and-timers).
