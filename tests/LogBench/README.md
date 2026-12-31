# LogBench (ASA) - test servers only

Times what one log line costs the thread that writes it, on AsaApi's bundled spdlog 0.16.2 / fmt 4.1.0. Used to measure the
async console log change ([docs/changes/async-console-log.md](../../docs/changes/async-console-log.md)). For test servers only, not live servers.

Build `LogBench.sln` (Release | x64) from this folder; it uses this repository's API headers and import library
(build the API first, or set `AsaApiDir` to another checkout). Copy `out\LogBench\` to
`ArkApi\Plugins\` on the test server, then over RCON:

```
LogBench.Run            500 lines x 3 rounds per logger
LogBench.Run 1000 5     lines (1-5000) and rounds (1-10), lines x rounds at most 10000
```

Each logger receives the same number of timed calls per round on the calling thread (the game thread for RCON).
The table includes `null` (formatting only), `console` (API console sink), `file` (API log file, no flush), `file+flush` (flushed every
line), `plugin` (what every plugin's `Log::GetLog()` does: console + file, flushed every line) and `async` (spdlog's
async logger on the same sinks, measuring the time to queue the line). The async workload starts after all synchronous
rounds, so its worker cannot write to their shared file during a synchronous sample. Older builds ran `async` at the
end of every round. The table goes to the RCON reply and to the API log, with
whether a console window was attached. The bench writes its lines to the API log too, so a long run can rotate
older log files out (1 MB x 5).

## Comparing the two shared logging paths

Install the updated test plugin alongside the AsaApi candidate. The same plugin DLL still supports `LogBench.Run` on v3.3. The compare mode looks up `AsaApiLogMessage` by name and reports when the host lacks the export.

```text
LogBench.Run compare 1500 3
LogBench.Run compare 5000 2
```

The `legacy` and `direct` rows send identical, preformatted info lines with the same plugin name to the shared console and file. Both paths flush each line. The test alternates which path goes first for each pair and excludes message generation and the warm-up from the timing. The final column sums the timed calls for each round. Use the two rows in the same table to compare the paths. The regular `LogBench.Run` includes message formatting in its timings.

## Separating the file write and flush

Run this mode against the existing API DLL. It uses the same legacy file sink as the original `file+flush` row and sends each preformatted info line through `log()` and then `flush()`. The `write`, `flush` and `total` rows report paired samples. The total spans both calls and includes the midpoint timer reading. Each run also performs 20 warm-up pairs. The measured lines go only to the file sink. The final report goes to RCON and the shared log after timing.

```text
LogBench.Run filesplit 500 1
LogBench.Run filesplit 1500 3
LogBench.Run filesplit 5000 2
```

Capture each full reply with the console minimized. The report identifies the slowest write, flush and combined pair with both timings and the round and line number. The `write` phase includes any rotation work. In the active log and rotated backups, look for `[LogBench.filesplit][info] bench <run ID> round <round> line <line>` using the run ID from the reply. A reported slow line at the start of a new log identifies the call associated with rotation. The legacy sink returns no write status, so the logs are also the check that the lines were written.

Run `LogBench.Run filepair 1500 3` to measure the cost of the complete legacy logger call alongside the split timings. It adds a `logger` row that includes message formatting and writes an equivalent record to the same file sink. Both paths use the same payload and equal-length prefixes, and alternate call order. Compare `logger` with `total` within the reply. Each pair writes two records, under `[LogBench.filewhole]` and `[LogBench.filesplit]` with matching run, round and line numbers.

## Testing what precedes file+flush

Run `LogBench.Run filecontext` with the console minimized. The command uses the same full legacy file+flush logger for two 5,000-line rounds in each condition. `alone` runs first. In `buffered`, 5,000 buffered file writes immediately precede each measured round, with auto-flush disabled for the burst. In `console`, 5,000 console writes immediately precede each measured round. The bursts are outside the reported timings. The console condition runs last so queued console work from this diagnostic stays out of the other conditions.

Capture the complete reply, including each round's median. Find the slowest samples in the API logs by `[LogBench.filecontext.<run ID>]`, round and line. The run writes about 40,000 file records and can rotate earlier records out of the retained logs. The file's starting position and other server logging can still affect rotation and tail latency.

## Comparing two builds

To see the async console change yourself: run `LogBench.Run 1500 1` a few times on the stock API build, then the same
on this fork's build, with the same LogBench DLL and the same console setup (visible or minimised, `-oldconsole` or not).
Compare the `plugin` and `console` rows. Set `"AsyncConsoleLog": false` under `settings` in the API's `config.json` to
get the old behaviour on this fork's build.

Remove LogBench from `ArkApi\Plugins\` when you're done.
