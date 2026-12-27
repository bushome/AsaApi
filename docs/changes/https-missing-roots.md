# HTTPS works when a root certificate is not installed yet

**Category:** bug fix · **Affects:** the cache download, the update check, and plugin requests with `VerifyHttpsCertificates` on

## Problem

The API gave OpenSSL the root certificates installed in Windows. Windows installs many of them only when a program first needs them, and only for programs that let Windows check the certificate. On a new server the root for a download address could be missing, and the cache download failed with `certificate verify failed`. Fonzie584 reported this.

## Change

- OpenSSL checks the certificates with the installed roots as before. Where that worked, nothing changes.
- If that check fails, Windows checks the same certificates, which lets it download a missing root. Its answer counts. Expired, untrusted and wrong certificates are still refused.
- A refused certificate is logged with the host and the reason, for example `HTTPS certificate of example.com refused: certificate has expired`. The same reason is logged once in a row.

The host name is checked after that, as before. Revoked certificates are not detected, also as before.

## Compatibility

No setting changes. Windows needs to reach its own certificate download (Windows Update). Behind a firewall that blocks it, a missing root still fails, now with the reason in the log.

## Testing

The check was compiled on Linux with stand-ins for the Windows functions and run against real TLS connections: root installed, root only known to Windows, unknown root, expired certificate, certificate for the wrong purpose, and an intermediate certificate the server did not send, with and without Windows finding it. All seven cases gave the expected result, twice each. The Windows build compiles with MinGW.

On a Windows test server (27 December 2026): a download address with an expired certificate was refused with `certificate has expired` in the log, and the cache then came from the next address. A root certificate that Windows still had to download has not been tried there yet.
