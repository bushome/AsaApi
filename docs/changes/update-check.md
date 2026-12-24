# A notice when a newer release is out

**Category:** updates · **Affects:** server owners

## Problem

A server didn't say when its API was out of date. Owners had to watch Discord, a website or this repository.

## Change

With the update check on, the API asks GitHub for the latest release of this repository when the map has loaded, and again every 24 hours. If that release is newer than the running one, it writes one warning with both versions and a link to the API log. It can also send the same line to a Discord channel.

It only reads the release's version. It never downloads, installs or replaces anything.

| Setting (under `settings` in `config.json`) | Default | Meaning |
|---|---|---|
| `UpdateCheck` | `false` | `true` turns the check on. While it is off, the log says so once per start and nothing is sent. |
| `UpdateWebhook` | `""` | Optional Discord webhook address. |

Both are read at startup. A `config.json` without them works as before, with the check off.

- **Log:** once per start for each new version. If the server is up to date, one line says so.
- **Discord:** once per new version, also across restarts. The version it was told about is kept in `ArkApi\UpdateCheck.json`; delete that file to be told again.
- **Clusters:** every server with the webhook sends its own message, so set `UpdateWebhook` on one server only.
- **No connection:** the log says so and the check runs again the next day. The server isn't held up: the request runs on a background thread.
- **What GitHub sees:** the server's IP address and the installed version, as with any request to its website. GitHub answers up to 60 such requests an hour for each IP address.

Set `VerifyHttpsCertificates` to `true` as well, so the answer is known to come from GitHub. The release's text and links are not used: the notice is built from the version number alone, and only if it has the form of this fork's version numbers.

## How to verify it yourself

1. Set `"UpdateCheck": true` and start a test server. After the map has loaded, the API log has a line starting with `Update check:`.
2. Run [`tests/UpdateCheckTests.cpp`](../../tests/UpdateCheckTests.cpp); the first lines of the file have the compiler command.

## Testing

This is the check from [AseApi-Aquatica](https://github.com/bushome/AseApi-Aquatica/blob/main/docs/changes/update-check.md), where it ran on two test servers against the real GitHub and Discord. Here only the version numbers and the calls into the API differ.

On 23 December 2026 this version was compiled on Linux with stand-ins for the API's timer, requests and log, and run against a local server in place of GitHub and Discord, with the same results.

On 24 December 2026 (server time) a Visual Studio build of 3.3 ran on the ASA test server (29 plugins) with the check on, against the real GitHub and Discord:

- It reported itself as the latest version.
- A copy of the same build with its version changed to 3.1 logged that 3.2 is available, with the link, and posted the same line to Discord once. After a restart it logged the line again and posted nothing.
