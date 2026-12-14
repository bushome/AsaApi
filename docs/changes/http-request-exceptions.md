# HTTP request threads catch every exception type

**Category:** bug fix · **Affects:** plugins that use the API's HTTP requests (webhooks, web APIs)

## Problem

The HTTP request functions run on detached threads and only caught `Poco::Exception`. Any other exception escaping one (`std::bad_alloc`, a stream failure, anything thrown below Poco) ended in `std::terminate` and took the server down. The synchronous GET had the same gap on the caller's thread.

## Change

`std::exception` and catch-all handlers sit next to each existing handler. The request is still reported to its callback as failed, and the error is logged unless `SuppressHttpErrors` is set.

## Compatibility

No change for plugins.

## Testing

A plugin webhook to a real Discord webhook and to a host that doesn't resolve: both handled normally. The failure this guards against, a non-Poco exception on a request thread, was not provoked in game. See [TESTING.md](../../TESTING.md#fixes).
