# HTTP form fields are encoded, and 201 and 202 replies keep their body

**Category:** bug fixes · **Affects:** plugins that use `API::Requests`

## Problem

- The `CreatePostRequest` overloads that take field names and values escaped them the way JSON does. `&`, `=`, `+` and `%` were sent as they are, so a value could be cut off or read as another field, and `/` arrived as `\/`.
- A reply with a status such as 201 (created) or 202 (accepted) counted as a success, but the plugin was given the text `201 Created` instead of what the server sent.

## Change

- Names and values are form encoded. A value that is already encoded, such as `already%20done`, is sent unchanged.
- The body of every 2xx reply reaches the plugin. If it is empty, the plugin gets the code and reason as before (`204 No Content`), except for a 200, which stays empty.

Failed requests still give the code and reason.

## Compatibility

No exported signature changes. A plugin that compared the text with `201 Created` to detect success should use the `success` value.

## Testing

The request code was compiled on Linux with stand-ins for Windows and the game and run against a local server: 160 checks passed, including all earlier ones for cut-off replies. Not yet run on a server.
