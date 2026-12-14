# Header fixes: `BoolIdentityConcept` and `FNPCSpawnEntry::EscortClass`

**Category:** game compatibility and headers · **Affects:** plugin builds

## `BoolIdentityConcept` under `/Zc:__cplusplus`

`UE::Core::Private::BoolIdentityConcept` is declared in both `Templates/Requires.h` and `Templates/UnrealTypeTraits.h`. With `/Zc:__cplusplus`, where `__cplusplus` reports C++20, both declarations are active and plugins fail to build with C2086 / C7571. Both are now guarded so whichever header is included first defines it.

## `FNPCSpawnEntry::EscortClass`

The UE 5.8 game build added `EscortClass` to `FNPCSpawnEntry` (the struct is 304 bytes). The field is declared, so plugins that read or build spawn entries use the current layout.

## Compatibility

Plugins that use `FNPCSpawnEntry` should be rebuilt against these headers.

Also merged into upstream AsaApi after 2.11.

## How to verify it yourself

1. Build any plugin against these headers with `/Zc:__cplusplus` (and C++20). **Stock 2.11 headers:** C2086 / C7571 on `BoolIdentityConcept`. **Fork:** builds.
2. In a plugin, `static_assert(sizeof(FNPCSpawnEntry) == 304);` compiles against these headers (UE 5.8 game builds).

## Testing

AsaApi and every plugin on the test cluster build with these headers. See [TESTING.md](../../TESTING.md#fixes).
