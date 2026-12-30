#!/usr/bin/env python3
"""List the files MAVLink's C generator reads for a dialect, as a depfile for the build.

Usage: mavlink_inputs.py <mavlink_source_dir> <dialect> <stamp>

Writes <stamp>.d, which makes <stamp> depend on the dialect's XML files and pymavlink's generator, then <stamp>.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap

from generators.mavlink_instance_fields import resolve_includes


def generator_inputs(mavlink_dir: Path, dialect: str) -> list[Path]:
    """Return every file mavgen reads to generate the C headers of a dialect."""
    xml_paths = resolve_includes(mavlink_dir / "message_definitions" / "v1.0", dialect)
    if not xml_paths:
        raise FileNotFoundError(f"Could not find {dialect}.xml in {mavlink_dir}")
    generator = mavlink_dir / "pymavlink" / "generator"
    return [
        *xml_paths,
        mavlink_dir / "pymavlink" / "tools" / "mavgen.py",
        *sorted(generator.glob("*.py")),
        generator / "mavschema.xsd",
        *sorted(path for path in generator.glob("C/include_*/*") if path.is_file()),
    ]


def _escape(path: Path) -> str:
    return path.as_posix().replace("$", "$$").replace("#", "\\#").replace(" ", "\\ ")


def depfile(target: Path, inputs: list[Path]) -> str:
    """Return a Makefile rule by which target depends on inputs."""
    return " \\\n  ".join([f"{_escape(target)}:", *map(_escape, inputs)]) + "\n"


def main() -> None:
    if len(sys.argv) != 4:
        print(f"Usage: {sys.argv[0]} <mavlink_source_dir> <dialect> <stamp>", file=sys.stderr)
        sys.exit(1)

    stamp = Path(sys.argv[3])
    # A file that is missing would make the build run this every time.
    inputs = [path for path in generator_inputs(Path(sys.argv[1]), sys.argv[2]) if path.exists()]
    stamp.with_name(f"{stamp.name}.d").write_text(depfile(stamp, inputs), encoding="utf-8")
    stamp.write_text("", encoding="utf-8")


if __name__ == "__main__":
    main()
