#!/usr/bin/env python3
"""Run a link and report its time, output size and peak memory (CMake option QGC_LINK_REPORT).

CMake puts it in front of each link: link_launcher.py --log <file> -- <linker command>. The link's output and
exit code pass through, and a problem with the report never fails the link. Stdlib-only.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path, PurePath

import _bootstrap as _bootstrap
from common.format import format_bytes, format_delta_bytes, format_duration

if sys.platform != "win32":
    import resource


def output_path(command: list[str]) -> str | None:
    """Return the file that a GCC-style (-o FILE) or MSVC-style (/out:FILE) link command writes."""
    for index, argument in enumerate(command):
        if argument[:5].lower() in ("/out:", "-out:"):
            return argument[5:]
        if argument == "-o" and index + 1 < len(command):
            return command[index + 1]
    return None


def measurable(command: list[str]) -> list[str]:
    """Keep mold from linking in a process of its own, whose memory the launcher cannot see."""
    for argument in command:
        option, _, linker = argument.partition("=")
        if option in ("-fuse-ld", "--ld-path") and PurePath(linker).name in ("mold", "ld.mold"):
            return [*command, "-Wl,--no-fork"]
    return command


def peak_memory() -> int | None:
    """Return the memory in bytes of the largest process the link ran, or None on Windows."""
    if sys.platform == "win32":
        return None
    peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    return peak if sys.platform == "darwin" else peak * 1024


def previous_size(log: Path, output: str) -> int | None:
    """Return the size of *output* after its last logged link."""
    if not log.exists():
        return None
    for line in reversed(log.read_text(encoding="utf-8").splitlines()):
        try:
            entry = json.loads(line)
            if entry["output"] == output:
                return int(entry["bytes"])
        except (ValueError, KeyError, TypeError):
            continue  # Another link was writing the line, or the build stopped in the middle of it.
    return None


def report(log: Path, output: str, seconds: float) -> str:
    """Append the link to *log* and return its summary line."""
    size = Path(output).stat().st_size
    peak = peak_memory()
    before = previous_size(log, output)
    entry = {
        "time": round(time.time()),
        "output": output,
        "seconds": round(seconds, 3),
        "bytes": size,
        "peak_memory_bytes": peak,
    }
    with log.open("a", encoding="utf-8") as file:
        file.write(json.dumps(entry) + "\n")

    change = "" if before is None else f" ({format_delta_bytes(size - before)} since last link)"
    memory = "" if peak is None else f", peak memory {format_bytes(peak)}"
    return (
        f"{PurePath(output).name}: {format_duration(seconds)}, {format_bytes(size)}{change}{memory}"
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run a link and report its time, size and memory.")
    parser.add_argument("--log", type=Path, required=True, help="JSON Lines file to append to")
    parser.add_argument("command", nargs="+", help="link command, after --")
    args = parser.parse_args(argv)

    start = time.monotonic()
    try:
        exit_code = subprocess.call(measurable(args.command))
    except OSError as error:
        print(f"link_launcher: {error}", file=sys.stderr)
        return 127
    except KeyboardInterrupt:
        return 130
    seconds = time.monotonic() - start
    if exit_code != 0:
        return exit_code if exit_code > 0 else 128 - exit_code

    output = output_path(args.command)
    if output is not None:
        try:
            print(report(args.log, output, seconds), flush=True)
        except (OSError, ValueError) as error:
            print(f"link_launcher: no report: {error}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
