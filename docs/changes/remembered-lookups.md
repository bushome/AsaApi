# Plugins remember what they looked up

**Category:** performance · **Affects:** plugins built with the 3.3 headers

## Problem

Every field access, native call and bitfield access looked its name up in the offsets table: it copied the name into a string, hashed all of it (about 80 characters) and searched a table of some 700,000 entries. The result never changes while the server runs. A plugin that goes through thousands of creatures or structures did this for every field of every one of them.

## Change

- `Fields.h` and the new `NameCache.h` keep a small table in each plugin DLL. The first use of a name asks the API as before, later uses take the result from the table.
- The wrappers themselves (`...Field()`, `NativeCall`) are unchanged, and so is every plugin's code. A name that is put together at run time is looked up each time, as before.
- `GetBlueprint` and `GetClassBlueprint` build the path of a class once. An entry is only used while the names of the class and its package still match, so a class that was unloaded can't return another one's path.
- `GetDllName`, which every message uses, asks Windows once.

## Compatibility

Nothing is exported for this. A plugin built with these headers also runs on older AsaApi versions, and a plugin that isn't rebuilt works as before, without the gain. A missing name is reported the same way as before, each time it is used. The table takes 32 KB in each plugin.

## Testing

[`tests/NameCacheTests.cpp`](../../tests/NameCacheTests.cpp) compiles the real headers with a stand-in for the API and was run as a Windows program under Wine: fields, functions, globals and bitfields, equal names used for different things, missing names, names that can change, and four threads at once. All 17 checks passed.

A stand-alone benchmark on Linux with 700,000 names of 82 characters and a hash identical to MSVC's took about 135 ns per access before and 20 ns after. Not yet measured on a server.
