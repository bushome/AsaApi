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


def run(probe, dll, directory, mode, async_console):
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
    (directory / "config.json").write_text(json.dumps({"settings": settings}), encoding="ascii")

    result = subprocess.run(
        [directory / "Probe.exe", mode], cwd=directory, capture_output=True, timeout=30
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("probe", type=Path)
    parser.add_argument("v33_dll", type=Path)
    parser.add_argument("candidate_dll", type=Path)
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


if __name__ == "__main__":
    main()
