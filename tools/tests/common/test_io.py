"""Tests for tools/common/io.py."""

from __future__ import annotations

import io
import tarfile
import zipfile
from typing import TYPE_CHECKING

import pytest
from common.io import (
    atomic_write,
    extract_tar_data,
    extract_zip_safe,
    sha256_file,
    verify_sha256_sidecar,
    write_json,
    write_text_if_changed,
)

if TYPE_CHECKING:
    from pathlib import Path

pytestmark = pytest.mark.windows


def test_write_json_without_indent_writes_one_line(tmp_path: Path) -> None:
    target = tmp_path / "x.json"
    write_json(target, {"k": ["v", "é"]}, indent=None)
    assert target.read_bytes() == '{"k": ["v", "é"]}\n'.encode()


def test_atomic_write_cleans_up_tmp_on_failure(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    target = tmp_path / "z.txt"

    def boom(*args: object, **kwargs: object) -> None:
        raise OSError("disk full")

    monkeypatch.setattr("os.replace", boom)
    with pytest.raises(OSError, match="disk full"):
        atomic_write(target, "x")
    assert not list(tmp_path.glob(".z.txt.*"))


def test_write_text_if_changed_and_sha256_file(tmp_path: Path) -> None:
    target = tmp_path / "generated" / "output.txt"
    assert write_text_if_changed(target, "first") is True
    assert write_text_if_changed(target, "first") is False
    assert write_text_if_changed(target, "second") is True
    assert target.read_text(encoding="utf-8") == "second"

    payload = tmp_path / "payload.bin"
    payload.write_bytes(b"abc")
    assert sha256_file(payload) == (
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    )


def test_verify_sha256_sidecar_rejects_invalid_content(tmp_path: Path) -> None:
    artifact = tmp_path / "QGroundControl.dmg"
    artifact.write_bytes(b"disk image")
    checksum = artifact.with_name(f"{artifact.name}.sha256")

    invalid_entries = (
        f"{'0' * 64}  {artifact.name}\n",
        f"{sha256_file(artifact)}  another.dmg\n",
        "not a checksum\n",
        f"{sha256_file(artifact)}  {artifact.name}\nextra\n",
    )
    for content in invalid_entries:
        checksum.write_text(content, encoding="utf-8")
        with pytest.raises(ValueError):
            verify_sha256_sidecar(artifact, checksum)


def test_extract_tar_data_rejects_traversal(tmp_path: Path) -> None:
    archive_path = tmp_path / "unsafe.tar"
    with tarfile.open(archive_path, "w") as archive:
        info = tarfile.TarInfo("../escape.txt")
        info.size = 1
        archive.addfile(info, io.BytesIO(b"x"))

    with pytest.raises(tarfile.FilterError):
        extract_tar_data(archive_path, tmp_path / "output")
    assert not (tmp_path / "escape.txt").exists()


def test_extract_zip_safe_allows_nested_files_and_rejects_traversal(tmp_path: Path) -> None:
    unsafe_archive = tmp_path / "unsafe.zip"
    with zipfile.ZipFile(unsafe_archive, "w") as archive:
        archive.writestr("../escape.txt", "x")
    with pytest.raises(ValueError, match="Unsafe zip member"):
        extract_zip_safe(unsafe_archive, tmp_path / "unsafe-output")
    assert not (tmp_path / "escape.txt").exists()

    safe_archive = tmp_path / "safe.zip"
    with zipfile.ZipFile(safe_archive, "w") as archive:
        archive.writestr("dir/file.txt", "content")
    extract_zip_safe(safe_archive, tmp_path / "safe-output")
    assert (tmp_path / "safe-output" / "dir" / "file.txt").read_text(encoding="utf-8") == "content"
