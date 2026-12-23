#!/usr/bin/env python3
"""Check that an AppImage runs on the oldest distribution it supports, without running it there.

Reads every ELF file, including plugins and libraries that load only on demand, and fails when one
needs a library that is neither in the AppImage's usr/lib nor one that every desktop has
(SYSTEM_LIBRARIES), or a newer glibc, libstdc++ or libgcc symbol version than OLDEST_DISTRO's
libraries define. It only reads the files, so it covers an architecture that no boot test runs in a
container.

verify_executable.py --type appimage audits the AppImage before its boot test.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import gh_error, write_step_summary
from common.markdown import code_block, code_span, md_table, more_items, summary_section
from common.proc import run_captured

from ci.packaging.artifact_report import extract_appimage

TOOL_TIMEOUT_SECONDS = 120
SUMMARY_PROBLEMS = 30
ELF_MAGIC = b"\x7fELF"

# The newest versions that the oldest supported distribution's libc6, libstdc++6 and libgcc-s1 define.
# To move to another distribution, list its versions with readelf --version-info on libc.so.6,
# libstdc++.so.6 and libgcc_s.so.1.
OLDEST_DISTRO = "Ubuntu 24.04"
NEWEST_VERSIONS = {
    "GLIBC": (2, 39),
    "GLIBCXX": (3, 4, 33),
    "CXXABI": (1, 3, 15),
    "GCC": (14, 0, 0),
}
# Versions without an order. A newer glibc adds others, such as GLIBC_ABI_GNU2_TLS.
NAMED_VERSIONS = frozenset({"GLIBC_ABI_DT_RELR", "CXXABI_FLOAT128", "CXXABI_TM_1"})

# What linuxdeploy leaves to the system: glibc, the graphics and sound stack, and libraries that must
# match it or the desktop's configuration.
SYSTEM_LIBRARIES = frozenset(
    {
        "ld-linux-aarch64.so.1",
        "ld-linux-x86-64.so.2",
        "libEGL.so.1",
        "libGL.so.1",
        "libGLX.so.0",
        "libICE.so.6",
        "libSM.so.6",
        "libX11-xcb.so.1",
        "libX11.so.6",
        "libasound.so.2",
        "libc.so.6",
        "libcom_err.so.2",
        "libdl.so.2",
        "libdrm.so.2",
        "libfontconfig.so.1",
        "libfreetype.so.6",
        "libfribidi.so.0",
        "libgbm.so.1",
        "libgcc_s.so.1",
        "libgmp.so.10",
        "libgpg-error.so.0",
        "libharfbuzz.so.0",
        "libm.so.6",
        "libpthread.so.0",
        "libresolv.so.2",
        "libstdc++.so.6",
        "libwayland-client.so.0",
        "libxcb-dri3.so.0",
        "libxcb-glx.so.0",
        "libxcb.so.1",
        "libz.so.1",
    }
)
# Plugins for a desktop's own service. Where that is not installed, Qt goes on without the plugin.
DESKTOP_PLUGINS = {
    # GTK itself links the others.
    "libqgtk3.so": frozenset(
        {
            "libatk-1.0.so.0",
            "libcairo-gobject.so.2",
            "libcairo.so.2",
            "libgdk-3.so.0",
            "libgdk_pixbuf-2.0.so.0",
            "libgtk-3.so.0",
            "libpango-1.0.so.0",
            "libpangocairo-1.0.so.0",
        }
    ),
    "libqtexttospeech_speechd.so": frozenset({"libspeechd.so.2"}),
}

_LIBRARY = re.compile(r"\(NEEDED\)\s+Shared library: \[(?P<name>[^\]]+)\]")
# An entry of readelf's "Version needs" section; the definitions list Name last.
_NEED = re.compile(
    r"^\s+0x[0-9a-f]+:\s+Name: (?P<tag>(?P<family>GLIBC|GLIBCXX|CXXABI|GCC)_(?P<version>\S+))"
    r"\s+Flags: (?P<flags>.*?)\s+Version: ",
    re.MULTILINE,
)


@dataclass(frozen=True)
class Need:
    """A symbol version that a file needs; *number* is empty for a named version."""

    tag: str
    family: str
    number: tuple[int, ...]

    @property
    def supported(self) -> bool:
        if self.tag in NAMED_VERSIONS:
            return True
        return bool(self.number) and self.number <= NEWEST_VERSIONS[self.family]


def parse_needs(text: str) -> list[Need]:
    """Return the system library versions in ``readelf --version-info --wide`` output.

    The dynamic loader starts a program despite a missing weak version, so those are left out.
    """
    needs = []
    for match in _NEED.finditer(text):
        if "WEAK" in match["flags"]:
            continue
        numeric = re.fullmatch(r"\d+(\.\d+)*", match["version"])
        number = tuple(map(int, match["version"].split("."))) if numeric else ()
        needs.append(Need(match["tag"], match["family"], number))
    return needs


def elf_files(root: Path) -> list[Path]:
    """Return the ELF files under *root*, skipping symbolic links."""
    found = []
    for directory, _dirs, names in os.walk(root):
        for name in names:
            path = Path(directory) / name
            if path.is_symlink() or not path.is_file():
                continue
            with path.open("rb") as stream:
                if stream.read(4) == ELF_MAGIC:
                    found.append(path)
    return sorted(found)


def read_needs(path: Path) -> tuple[list[str], list[Need]]:
    """Return the libraries *path* loads and the system library versions it needs."""
    result = run_captured(
        ["readelf", "--dynamic", "--version-info", "--wide", str(path)],
        env={**os.environ, "LC_ALL": "C"},
        timeout=TOOL_TIMEOUT_SECONDS,
    )
    if result.returncode != 0:
        raise RuntimeError(f"readelf failed for {path.name}: {result.stderr.strip()}")
    return _LIBRARY.findall(result.stdout), parse_needs(result.stdout)


def _dotted(number: tuple[int, ...]) -> str:
    return ".".join(map(str, number))


def audit_tree(root: Path) -> tuple[int, dict[str, tuple[Need, str]], list[str]]:
    """Return *root*'s ELF file count, each family's newest need with its file, and the problems."""
    files = elf_files(root)
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        needs = list(pool.map(read_needs, files))
    bundled = {path.name for path in (root / "usr" / "lib").glob("*")}
    newest: dict[str, tuple[Need, str]] = {}
    problems = []
    for path, (libraries, file_needs) in zip(files, needs, strict=True):
        relative = path.relative_to(root).as_posix()
        available = bundled | SYSTEM_LIBRARIES | DESKTOP_PLUGINS.get(path.name, frozenset())
        if absent := sorted(set(libraries) - available):
            problems.append(f"{relative}: {', '.join(absent)} not bundled")
        for need in file_needs:
            if need.family not in newest or need.number > newest[need.family][0].number:
                newest[need.family] = (need, relative)
        if missing := [need.tag for need in file_needs if not need.supported]:
            problems.append(f"{relative}: {', '.join(missing)} not in {OLDEST_DISTRO}")
    if "GLIBC" not in newest:
        raise RuntimeError(f"no glibc version found in {len(files)} ELF files")
    return len(files), newest, problems


def audit_appimage(package: Path) -> bool:
    """Audit *package*'s ELF files; annotate and summarize; return whether it passed."""
    try:
        with tempfile.TemporaryDirectory(
            prefix="qgc-abi-", dir=os.environ.get("RUNNER_TEMP") or None
        ) as work_dir:
            files, newest, problems = audit_tree(extract_appimage(package, Path(work_dir)))
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        gh_error(f"Cannot audit {package.name}: {error}", title="AppImage audit")
        return False

    for problem in problems:
        print(problem)
    if problems:
        gh_error(
            f"{package.name} has {len(problems)} library problems: {problems[0]}",
            title="AppImage audit",
        )
    else:
        print(
            f"{package.name} or {OLDEST_DISTRO} has every library that its {files} ELF files need"
        )

    shown = problems[:SUMMARY_PROBLEMS]
    if len(problems) > len(shown):
        shown.append(more_items(len(problems) - len(shown)))
    table = md_table(
        ("Library version", "Newest needed", f"In {OLDEST_DISTRO}", "Needed by"),
        [
            (
                family,
                _dotted(newest[family][0].number) or newest[family][0].tag,
                _dotted(NEWEST_VERSIONS[family]),
                newest[family][1],
            )
            for family in NEWEST_VERSIONS
            if family in newest
        ],
    )
    write_step_summary(
        summary_section(
            "AppImage audit",
            [
                ("Result", "failed" if problems else "passed"),
                ("Package", code_span(package.name)),
                ("ELF files", files),
                ("Library problems", len(problems)),
            ],
            body="\n\n".join([table, *([code_block("\n".join(shown))] if shown else [])]),
        )
    )
    return not problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("appimage", type=Path)
    args = parser.parse_args(argv)
    return 0 if audit_appimage(args.appimage) else 1


if __name__ == "__main__":
    raise SystemExit(main())
