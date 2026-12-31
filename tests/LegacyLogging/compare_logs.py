"""Run one v3.3-header probe against the published and candidate DLLs."""

import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


TIMESTAMP = re.compile(rb"(?m)^\d{2}/\d{2}/\d{2} \d{2}:\d{2} ")
THREAD_LINE = re.compile(rb"thread (\d+) line (\d+)$")
DEFAULT_NAME = re.compile(r"ArkApi_\d+_\d{4}-\d{2}-\d{2}_\d{2}-\d{2}\.log")
PREFIX = b"[LegacyLoggingProbe]"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run(probe, dll, directory, mode, async_console, existing_log=None):
    directory.mkdir()
    shutil.copy2(probe, directory / "Probe.exe")
    shutil.copy2(dll, directory / "AsaApi.dll")
    settings = {"AsyncConsoleLog": async_console}
    if mode == "default-name":
        (directory / "logs").mkdir()
    else:
        settings["StaticLogPath"] = "probe.log"
    if mode == "rotation-failure":
        (directory / "probe.log").write_bytes(b"F" * (1024 * 1024))
    elif existing_log is not None:
        (directory / "probe.log").write_bytes(existing_log)
    (directory / "config.json").write_text(json.dumps({"settings": settings}), encoding="ascii")

    launch = {}
    if mode == "shared-console":
        startup = subprocess.STARTUPINFO()
        startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = subprocess.SW_HIDE
        launch = {"startupinfo": startup, "creationflags": subprocess.CREATE_NEW_CONSOLE}
    result = subprocess.run(
        [directory / "Probe.exe", mode], cwd=directory, capture_output=True, timeout=30, **launch
    )
    require(result.returncode == 0, f"{directory.name} exited {result.returncode}: {result.stderr!r}")
    logs = sorted(directory.rglob("*.log"))
    if mode == "default-name":
        require(len(logs) == 1 and DEFAULT_NAME.fullmatch(logs[0].name), "Default log name changed")
        return {"default": TIMESTAMP.sub(b"", logs[0].read_bytes())}
    if mode == "rotate":
        expected_names = {"probe.log", *(f"probe.{index}.log" for index in range(1, 6))}
        require({log.name for log in logs} == expected_names, "Rotated log names or retention changed")
        require(all(0 < log.stat().st_size <= 1024 * 1024 for log in logs), "Rotation size limit failed")
    return {log.name: TIMESTAMP.sub(b"", log.read_bytes()) for log in logs}


def normalized_basic(log):
    require(log.endswith(b"\r\n"), "Missing final CRLF")
    lines = log[:-2].split(b"\r\n")
    other_lines = []
    thread_lines = [[] for _ in range(6)]
    for line in lines:
        match = THREAD_LINE.search(line)
        if match:
            thread, index = map(int, match.groups())
            require(line.startswith(PREFIX + b"[info] "), "Thread line prefix or severity changed")
            thread_lines[thread].append(index)
        else:
            other_lines.append(line)
    require(all(lines == list(range(125)) for lines in thread_lines), "Lost, duplicate, or reordered thread lines")
    expected = [
        b"[trace] trace-before-info",
        b"[debug] debug-before-info",
        b"[info] auto-flush-info",
        b"[warning] auto-flush-warning",
        b"[error] auto-flush-error",
        b"[critical] auto-flush-critical",
        b"[off] off-before-manual-flush",
        b"[debug] debug-before-manual-flush",
        b"[warning] file-warning-after-filter",
        b"[info] long " + b"L" * 40_000,
        b"[debug] normal-exit-flush",
    ]
    require(other_lines == [PREFIX + line for line in expected], "Expected basic log lines or levels changed")
    return other_lines, thread_lines


def verify_shared(log):
    require(log.endswith(b"\r\n"), "Shared log is missing its final CRLF")
    prefix = b"[SharedProbe]"
    thread_lines = [[] for _ in range(4)]
    other_lines = []
    for line in log[:-2].split(b"\r\n"):
        match = THREAD_LINE.search(line)
        if match:
            thread, index = map(int, match.groups())
            require(line.startswith(prefix + b"[info] "), "Shared thread line prefix or severity changed")
            thread_lines[thread].append(index)
        else:
            other_lines.append(line)
    expected = [
        prefix + b"[trace] trace-before-info",
        prefix + b"[debug] debug-before-info",
        prefix + b"[info] info-with-{braces}",
        prefix + b"[warning] warning",
        prefix + b"[error] error",
        prefix + b"[critical] critical",
        b"[UTF8][info] a\0\xc3\xa9",
        prefix + b"[info] ",
        prefix + b"[info] " + b"L" * 40_000,
        prefix + b"[debug] normal-exit-flush",
    ]
    require(other_lines == expected, "Shared log text, byte lengths, or levels changed")
    require(all(lines == list(range(125)) for lines in thread_lines), "Shared log lost or reordered thread lines")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("v33_dll", type=Path)
    parser.add_argument("candidate_dll", type=Path)
    parser.add_argument("--shared-probe", type=Path, help="Executable linked against the new shared log export")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="asaapi-legacy-log-") as scratch:
        root = Path(scratch)
        for mode, async_console in [("basic", True), ("basic", False), ("rotate", True), ("default-name", True)]:
            baseline = run(args.probe, args.v33_dll, root / f"v33-{mode}-{async_console}", mode, async_console)
            candidate = run(args.probe, args.candidate_dll, root / f"candidate-{mode}-{async_console}", mode, async_console)
            if mode == "basic":
                baseline = normalized_basic(baseline["probe.log"])
                candidate = normalized_basic(candidate["probe.log"])
            require(baseline == candidate, f"File output differs for {mode}, AsyncConsoleLog={async_console}")
            print(f"PASS {mode}, AsyncConsoleLog={async_console}")

        logs = run(args.probe, args.candidate_dll, root / "candidate-failure", "rotation-failure", False)
        expected = PREFIX + b"[info] file recovered after rotation failure\r\n"
        require(logs["probe.log"] == expected, "Recovery output differs")
        require(logs["probe.1.log"] == b"F" * (1024 * 1024), "Rotation failure lost the previous log")
        print("PASS rotation failure containment and recovery")

        existing_log = b"Line written before the current process started\r\n"
        logs = run(args.probe, args.candidate_dll, root / "candidate-existing-log", "basic", False, existing_log)
        contents = logs["probe.log"]
        require(contents.startswith(existing_log), "Opening an existing log lost its previous contents")
        normalized_basic(contents[len(existing_log):])
        print("PASS appending to an existing log")

        if args.shared_probe:
            for async_console in (True, False):
                logs = run(args.shared_probe, args.candidate_dll, root / f"shared-{async_console}", "shared", async_console)
                verify_shared(logs["probe.log"])
                print(f"PASS new shared log entry point, AsyncConsoleLog={async_console}")
                run(args.shared_probe, args.candidate_dll, root / f"shared-console-{async_console}", "shared-console", async_console)
                print(f"PASS new shared log console output and info color, AsyncConsoleLog={async_console}")


if __name__ == "__main__":
    main()
