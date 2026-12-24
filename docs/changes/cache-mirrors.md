# The offsets cache comes from the next address when one doesn't have it

**Category:** bug fix · **Affects:** servers with `AutomaticCacheDownload` turned on

## Problem

`DownloadCacheURLs` lists several addresses, but the next one was only tried when the connection failed. If the first address answered but didn't have the file, or had a broken one, the API waited 30 to 60 seconds and asked the same address again. After a game update the server could wait there while another address already had the cache.

With a good local cache, a failed update check was tried three times with the same wait in between, which held up the start by one to two minutes.

## Change

- **No local cache for this executable:** every address is tried in order: one that can't be reached, doesn't have the file or has a broken one is skipped. The API waits 30 to 60 seconds only when none of them worked.
- **Good local cache:** each address is asked at most once, and the server starts with the local cache if no update can be fetched.
- **The address a cache came from is stored** in `cached_source.txt`, next to the cache files. Only that address and the ones listed before it may replace the cache, so while the first address is down its cache isn't swapped for another address's version.

## Compatibility

The setting names are unchanged. A cache stored by an older version is kept and compared with the first address that answers. Going back to an older API version works: it ignores the stored address. `cached_key.cache` keeps its format: some plugins read it at start-up and don't load when it has an extra field (seen with three plugins on a test server, error 1114).

## How to verify it yourself

On a test server, put an address that exists but doesn't have the file first, for example `"DownloadCacheURL": "https://example.com/"`, move `ArkApi\Cache` away and start. The log has one line for that address, then the download from the next one.

## Testing

[`tests/CacheMirrorTests.cpp`](../../tests/CacheMirrorTests.cpp) covers which address may replace a local cache. The start-up code itself was also compiled on Linux with stand-ins for the network and the file system and run through 11 cases: file missing on the first address, broken archive, no connection, nobody has the file yet, offline with a good cache, a newer cache that is broken, and automatic download turned off. All passed. On a test server (24 December 2026): a first address without the file, a good local cache, and a cache copied in while the server was waiting all worked. That run stored the address in `cached_key.cache`; the separate file has only been checked for plugins still loading with it in place.
