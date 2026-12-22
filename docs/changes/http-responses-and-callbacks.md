# Cut-off HTTP responses count as failed, and one plugin's callback can't lose another's response

**Since:** 3.2 · **Affects:** plugins that use the API's HTTP requests.

## Problem

- When the connection dropped or timed out after a 200 response had started, the callback got `success = true` with whatever part of the body had arrived, or an empty one. The HTTP library's stream ends early without an exception, and nothing checked for it. The synchronous GET had the same problem.
- Finished responses are handed to their callbacks in one loop. An exception from one plugin's callback ended the loop, and the other plugins' responses waiting in it were lost: their callbacks never ran.

## Change

- After reading a 200 response, the API checks the connection for an error and compares the body with `Content-Length`. If anything is missing, the request has failed: `success` is false, the body is empty, and the reason is logged unless `SuppressHttpErrors` is set.
- `success` is only true when the whole request completed.
- An exception from a response callback is logged with the plugin's name, and the remaining responses are still delivered. Crash reports name the plugin whose response callback was running.
- The connection objects and file handles in this code are closed by their owners on every path.

## Compatibility

No exports change and plugins don't need a rebuild. A plugin that accepted cut-off responses without noticing now sees a failed request. In the synchronous GET, `statusCode` can be 200 while `success` is false, so check `success`.

## Testing

The API's request code was compiled on Linux with the same library version (POCO 1.15.4) and stand-ins for Windows, and run against a server that cuts connections. GET, POST, form POST, PATCH, DELETE and the synchronous GET all gave these results:

| Response | Before | After |
|---|---|---|
| Complete: with a length, empty, chunked, or ended by closing | success | success, same body |
| 204, 500 | success, failure | unchanged |
| Closed before `Content-Length` bytes | success, partial body | failed |
| Chunked, closed inside a chunk or before the last one | success, partial body | failed |
| Connection reset | success, empty body | failed |
| Receive timeout part-way | success, empty body | failed |

With four of six callbacks in one tick throwing, all six ran and the four exceptions were logged.

On a test server with ASA 103.5 on 22 December 2026: PlayerLogin's Discord webhook was delivered over HTTPS. During an internet outage of about two hours, plugin requests failed with "Host not found" or a timeout, and the server kept running. The cut-off responses and throwing callbacks were not provoked in game.
