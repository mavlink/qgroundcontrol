#!/usr/bin/env python3
"""Run a link and report its time, code and file size, and peak memory (CMake option QGC_LINK_REPORT).

CMake puts it in front of each link: link_launcher.py --log <file> -- <linker command>. The link's output and
exit code pass through, and a problem with the report never fails the link. Stdlib-only.
"""

from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
import time
from pathlib import Path, PurePath
from typing import Any

import _bootstrap as _bootstrap
from common.format import format_bytes, format_delta_bytes, format_duration

if sys.platform != "win32":
    import resource

# Smaller programs, such as most tests, are only logged.
MIN_PRINTED_BYTES = 10 * 1024 * 1024

# ELF section type without contents in the file, and the flag of sections that are loaded into memory.
_SHT_NOBITS = 8
_SHF_ALLOC = 2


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


def code_size(path: Path) -> int | None:
    """Return the size of an ELF file's code and data, without debug information, or None for other formats."""
    with path.open("rb") as file:
        ident = file.read(16)
        if ident[:4] != b"\x7fELF":
            return None
        order = "<" if ident[5] == 1 else ">"
        is_64_bit = ident[4] == 2
        header = struct.Struct(order + ("HHIQQQIHHHHHH" if is_64_bit else "HHIIIIIHHHHHH"))
        section = struct.Struct(order + ("IIQQQQIIQQ" if is_64_bit else "10I"))
        fields = header.unpack(file.read(header.size))
        table_offset, count = fields[5], fields[11]
        file.seek(table_offset)
        table = file.read(section.size * count)
    size = 0
    for _, kind, flags, _, _, section_size, *_ in section.iter_unpack(table):
        if flags & _SHF_ALLOC and kind != _SHT_NOBITS:
            size += section_size
    return size


def previous_link(log: Path, output: str) -> dict[str, Any]:
    """Return the last logged link of *output*, or an empty entry."""
    if not log.exists():
        return {}
    for line in reversed(log.read_text(encoding="utf-8").splitlines()):
        try:
            entry = json.loads(line)
        except ValueError:
            continue  # Another link was writing the line, or the build stopped in the middle of it.
        if isinstance(entry, dict) and entry.get("output") == output:
            return entry
    return {}


def describe_size(name: str, size: int, before: int | None) -> str:
    """Return a size and its change since the last link."""
    change = "" if before is None else f" ({format_delta_bytes(size - before)})"
    return f"{name} {format_bytes(size)}{change}"


def report(log: Path, output: str, seconds: float) -> str | None:
    """Append the link to *log* and return its summary line, or None for a small program."""
    path = Path(output)
    size = path.stat().st_size
    code = code_size(path)
    peak = peak_memory()
    before = previous_link(log, output)
    entry = {
        "time": round(time.time()),
        "output": output,
        "seconds": round(seconds, 3),
        "bytes": size,
        "code_bytes": code,
        "peak_memory_bytes": peak,
    }
    with log.open("a", encoding="utf-8") as file:
        file.write(json.dumps(entry) + "\n")

    if size < MIN_PRINTED_BYTES:
        return None
    parts = [format_duration(seconds)]
    if code is not None:
        parts.append(describe_size("code", code, before.get("code_bytes")))
    parts.append(describe_size("file", size, before.get("bytes")))
    if peak is not None:
        parts.append(f"peak memory {format_bytes(peak)}")
    return f"{path.name}: {', '.join(parts)}"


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
            if summary := report(args.log, output, seconds):
                print(summary, flush=True)
        except (OSError, ValueError, TypeError, IndexError, struct.error) as error:
            print(f"link_launcher: no report: {error}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
