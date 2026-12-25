#!/usr/bin/env python3
"""
Analyze binary size using binutils.

Usage:
    size_analysis.py --binary PATH
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.format import format_bytes, format_count
from common.gh_actions import write_step_summary
from common.markdown import code_block, code_span, summary_section
from common.proc import run_captured


class BinaryAnalyzer:
    """Analyzes binary size and symbol information."""

    def __init__(self, binary_path: Path) -> None:
        if not binary_path.exists():
            raise FileNotFoundError(f"Binary not found: {binary_path}")
        self.binary_path = binary_path.resolve()

    def get_binary_size(self) -> int:
        """Return the size of the binary in bytes."""
        return self.binary_path.stat().st_size

    def get_stripped_size(self) -> int:
        """Return the size of the stripped binary in bytes."""
        with tempfile.NamedTemporaryFile(delete_on_close=False) as tmp:
            tmp.close()
            stripped = Path(tmp.name)
            shutil.copy2(self.binary_path, stripped)
            run_captured(["strip", str(stripped)], check=True)
            return stripped.stat().st_size

    def get_symbol_count(self) -> int:
        """Return the number of symbols in the binary."""
        try:
            result = run_captured(["nm", str(self.binary_path)])
            if result.returncode != 0:
                return 0
            return len(result.stdout.strip().splitlines())
        except (subprocess.SubprocessError, FileNotFoundError):
            return 0

    def get_section_sizes(self) -> str:
        """Return section sizes using the size command."""
        try:
            result = run_captured(["size", "-A", str(self.binary_path)], check=True)
            return result.stdout
        except (subprocess.SubprocessError, FileNotFoundError):
            return "Section sizes unavailable"

    def get_largest_symbols(self, limit: int = 20) -> str:
        """Return the size and name of the symbols that take the most file space, or ``""``."""
        try:
            result = run_captured(
                [
                    "nm",
                    "--print-size",
                    "--size-sort",
                    "--reverse-sort",
                    "--demangle",
                    str(self.binary_path),
                ],
                check=True,
            )
        except (subprocess.SubprocessError, FileNotFoundError):
            return ""
        file_size = self.get_binary_size()
        sizes: Counter[str] = Counter()
        counts: Counter[str] = Counter()
        for line in result.stdout.splitlines():
            _address, size, kind, name = line.split(maxsplit=3)
            # Zero-initialized data (b) takes no file space, and the linker's _TLS_MODULE_BASE_ has a
            # meaningless size.
            if kind in "bB" or int(size, 16) > file_size:
                continue
            # Static symbols share names: rcc calls the data of every resource file qt_resource_data.
            sizes[name] += int(size, 16)
            counts[name] += 1
        return "\n".join(
            f"{size / 1024:>9,.1f} KB  {name[:200]}"
            + (f" ({counts[name]}x)" if counts[name] > 1 else "")
            for name, size in sizes.most_common(limit)
        )

    def generate_summary(
        self,
        binary_size: int,
        stripped_size: int,
        symbol_count: int,
    ) -> str:
        """Generate the job summary's Binary size section."""
        collapsed = [("Section sizes", code_block(self.get_section_sizes()))]
        if symbols := self.get_largest_symbols():
            collapsed.append(("Largest symbols (top 20)", code_block(symbols)))
        return summary_section(
            "Binary size",
            [
                ("Binary", code_span(self.binary_path.name)),
                ("Size", f"{format_bytes(binary_size)} ({format_count(binary_size)} bytes)"),
                (
                    "Stripped",
                    f"{format_bytes(stripped_size)} ({format_count(stripped_size)} bytes)",
                ),
                ("Symbols", format_count(symbol_count)),
            ],
            collapsed=collapsed,
        )


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """Parse command line arguments."""
    parser = argparse.ArgumentParser(
        description="Analyze binary size using binutils",
    )
    parser.add_argument(
        "--binary",
        type=Path,
        required=True,
        help="Path to binary to analyze",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    """Main entry point."""
    args = parse_args(argv)

    try:
        analyzer = BinaryAnalyzer(args.binary)
    except FileNotFoundError as e:
        print(f"Error: {e}", file=sys.stderr)
        return 1

    print(f"Analyzing: {args.binary}")

    binary_size = analyzer.get_binary_size()
    print(f"Binary size: {binary_size} bytes")

    stripped_size = analyzer.get_stripped_size()
    print(f"Stripped size: {stripped_size} bytes")

    symbol_count = analyzer.get_symbol_count()
    print(f"Symbol count: {symbol_count}")

    if os.environ.get("GITHUB_STEP_SUMMARY"):
        summary = analyzer.generate_summary(binary_size, stripped_size, symbol_count)
        write_step_summary(summary)

    return 0


if __name__ == "__main__":
    sys.exit(main())
