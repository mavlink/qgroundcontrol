"""Tests for appimage_abi_audit.py."""

from __future__ import annotations

import subprocess
from typing import TYPE_CHECKING

import pytest
from ci.packaging import appimage_abi_audit
from ci.packaging.appimage_abi_audit import audit_appimage, elf_files, parse_needs

if TYPE_CHECKING:
    from pathlib import Path


def readelf_output(*needs: str) -> str:
    """readelf --dynamic --version-info --wide output for a file that needs each library and each
    ``<tag>[ WEAK]``."""
    lines = [
        " 0x000000000000000e (SONAME)             Library soname: [libself.so.1]",
        *(
            f" 0x0000000000000001 (NEEDED)             Shared library: [{need}]"
            for need in needs
            if ".so" in need
        ),
        "Version definition section '.gnu.version_d' contains 2 entries:",
        "  000000: Rev: 1  Flags: BASE  Index: 1  Cnt: 1  Name: libstdc++.so.6",
        "  0x001c: Rev: 1  Flags: none  Index: 2  Cnt: 1  Name: GLIBCXX_3.4.99",
        "",
        "Version needs section '.gnu.version_r' contains 1 entry:",
        "  000000: Version: 1  File: libc.so.6  Cnt: 9",
        "  0x0010:   Name: LIBBSD_9.9  Flags: none  Version: 31",
    ]
    for index, need in enumerate((need for need in needs if ".so" not in need), 2):
        tag, _, flags = need.partition(" ")
        lines.append(f"  0x{index * 16:04x}:   Name: {tag}  Flags: {flags or 'none'}  Version: 3")
    return "\n".join(lines) + "\n"


@pytest.mark.parametrize(
    ("tag", "supported"),
    [
        ("GLIBC_2.39", True),
        ("GLIBC_2.2.5", True),
        ("GLIBC_2.40", False),
        ("GLIBCXX_3.4.33", True),
        ("GLIBCXX_3.4.34", False),
        ("CXXABI_1.3.15", True),
        ("CXXABI_1.3.16", False),
        ("GCC_4.5.0", True),
        ("GCC_15.0.0", False),
        ("GLIBC_ABI_DT_RELR", True),
        ("GLIBC_ABI_GNU2_TLS", False),
        ("GLIBC_PRIVATE", False),
    ],
)
def test_versions_the_oldest_distribution_has(tag: str, supported: bool) -> None:
    (need,) = parse_needs(readelf_output(tag))
    assert (need.tag, need.supported) == (tag, supported)


def test_definitions_other_libraries_and_weak_needs_do_not_count() -> None:
    assert parse_needs(readelf_output("GLIBC_2.99 WEAK")) == []


def test_elf_files_skips_symlinks_and_other_files(tmp_path: Path) -> None:
    library = tmp_path / "usr" / "lib" / "liba.so.1"
    library.parent.mkdir(parents=True)
    library.write_bytes(b"\x7fELF...")
    (library.parent / "liba.so").symlink_to(library.name)
    (tmp_path / "AppRun").write_text("#!/bin/sh\n")
    assert elf_files(tmp_path) == [library]


@pytest.fixture
def audit(tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """Audit an AppImage of the given files, each with the versions it needs."""

    def run(needs: dict[str, list[str]]) -> bool:
        def extract(_package: Path, work_dir: Path) -> Path:
            for name in needs:
                path = work_dir / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"\x7fELF")
            return work_dir

        def readelf(cmd: list[str], **_kwargs: object) -> subprocess.CompletedProcess[str]:
            tags = next(tags for name, tags in needs.items() if cmd[-1].endswith(name))
            return subprocess.CompletedProcess(cmd, 0, readelf_output(*tags), "")

        monkeypatch.setattr(appimage_abi_audit, "extract_appimage", extract)
        monkeypatch.setattr(appimage_abi_audit, "run_captured", readelf)
        return audit_appimage(tmp_path / "QGC.AppImage")

    return run


def test_supported_appimage_passes_and_lists_its_newest_needs(audit, gh_summary: Path) -> None:
    assert audit(
        {
            "usr/bin/QGC": ["GLIBC_2.9", "GLIBCXX_3.4.32"],
            "usr/lib/libz.so": ["GLIBC_2.38", "GLIBC_ABI_DT_RELR"],
        }
    )
    summary = gh_summary.read_text(encoding="utf-8")
    assert "| Result | passed |" in summary
    assert "| GLIBC | 2.38 | 2.39 | usr/lib/libz.so |" in summary
    assert "| GLIBCXX | 3.4.32 | 3.4.33 | usr/bin/QGC |" in summary


def test_plugin_that_needs_newer_libraries_fails(
    audit, gh_summary: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    assert not audit(
        {
            "usr/bin/QGC": ["GLIBC_2.38"],
            "usr/plugins/new.so": ["GLIBC_2.41", "GLIBC_2.38", "GLIBC_ABI_GNU2_TLS"],
        }
    )
    problem = "usr/plugins/new.so: GLIBC_2.41, GLIBC_ABI_GNU2_TLS not in Ubuntu 24.04"
    assert (
        f"::error title=AppImage audit::QGC.AppImage has 1 library problems: {problem}"
    ) in capsys.readouterr().out
    summary = gh_summary.read_text(encoding="utf-8")
    assert "| Result | failed |" in summary
    assert problem in summary


def test_libraries_come_from_the_appimage_or_every_desktop(
    audit, capsys: pytest.CaptureFixture[str]
) -> None:
    files = {
        "usr/bin/QGC": ["GLIBC_2.38", "libc.so.6", "libgstplay-1.0.so.0"],
        "usr/lib/libgstplay-1.0.so.0": ["libGL.so.1"],
        "usr/plugins/platformthemes/libqgtk3.so": ["libgtk-3.so.0", "libpango-1.0.so.0"],
    }
    assert audit(files)
    # Only usr/lib is searched, and only the GTK theme may expect GTK from the desktop.
    files["usr/plugins/liblocal.so"] = []
    files["usr/plugins/libother.so"] = ["libgtk-3.so.0", "liblocal.so"]
    assert not audit(files)
    assert "usr/plugins/libother.so: libgtk-3.so.0, liblocal.so not bundled" in (
        capsys.readouterr().out
    )


@pytest.mark.parametrize("needs", [{}, {"usr/bin/QGC": []}], ids=["no ELF files", "no versions"])
def test_nothing_to_audit_fails(audit, needs, capsys: pytest.CaptureFixture[str]) -> None:
    assert not audit(needs)
    assert "Cannot audit QGC.AppImage: no glibc version found" in capsys.readouterr().out
