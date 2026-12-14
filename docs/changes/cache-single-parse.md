# Offsets cache parsed once, in a single pass

**Category:** performance · **Affects:** server startup

## Problem

On every boot the API checked both offsets cache files by parsing each one completely and building a set of every key, then threw the result away and parsed both files again from scratch, repeating the same checks. Both passes read the file a few bytes at a time through a stream.

## Change

- Each file is read into memory in one call and parsed from there, with the table reserved up front. The same checks apply as before: size limits, truncation, zero-length or oversized keys, duplicate keys, empty file.
- The maps parsed during the check are kept and used directly, instead of parsing the files a second time. A freshly downloaded cache is read as before.
- The number of offsets and bitfields loaded is logged.
- The file is held in memory only while it is parsed (about 67 MB for a current cache) and freed afterwards.

## Compatibility

Corrupt, truncated, duplicate-key, empty and missing files are rejected exactly as before. No change for plugins.

## How to verify it yourself

Run on a test server, never live. Our runs used ASA Steam builds from game 97.18 to 101.26 with AsaApi 2.11; the steps hold on any build where the functions involved are unchanged.

In game you can see the effect in the startup log:

1. Start the server on the stock DLL and on this fork with the same offsets cache.
2. Compare the time between the cache verification line and the next API line. On the fork the step is shorter, and the log shows the number of offsets and bitfields loaded.
3. Remove the cache folder and start again: the fork downloads and loads the cache as before.

The exact timings came from a stand-alone benchmark of the old and new parsing code over a real cache file. That benchmark will be added to `tests/`, reading your own server's cache files, and linked here.

## Testing

Stand-alone benchmark of the old and new code on real cache files (about 704,000 offsets and 13,000 bitfields): the verify-and-load step went from about 1.2–1.3 s to 0.34 s with identical resulting maps (checksum over every key and value), and the same results on nine invalid files. In game: boot with the cache present and with the cache folder removed (download path). See [TESTING.md](../../TESTING.md#config-cache-and-timers).
