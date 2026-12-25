"""Tests for allowlisted public S3 operations."""

from __future__ import annotations

import subprocess

import common.aws as aws
import pytest


def test_public_s3_uri_rejects_unapproved_or_unsafe_destinations() -> None:
    assert aws.public_s3_uri("qgroundcontrol", "builds/main/qgc.bin") == (
        "s3://qgroundcontrol/builds/main/qgc.bin"
    )
    for bucket, key in (
        ("other", "builds/main/qgc.bin"),
        ("qgroundcontrol", "../secret"),
        ("qgroundcontrol", "/absolute"),
        ("qgroundcontrol", "path\\windows"),
    ):
        with pytest.raises(ValueError):
            aws.public_s3_uri(bucket, key)


def test_s3_object_exists_uses_validated_bucket_and_key(monkeypatch: pytest.MonkeyPatch) -> None:
    calls: list[list[str]] = []

    def run(command, **_kwargs):
        calls.append(command)
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setattr(aws, "run_captured", run)
    assert aws.s3_object_exists("qgroundcontrol", "builds/main/qgc.bin") is True
    assert calls == [
        [
            "aws",
            "s3api",
            "head-object",
            "--bucket",
            "qgroundcontrol",
            "--key",
            "builds/main/qgc.bin",
        ]
    ]

    monkeypatch.setattr(
        aws,
        "run_captured",
        lambda command, **_kwargs: subprocess.CompletedProcess(command, 1, "", "missing"),
    )
    assert aws.s3_object_exists("qgroundcontrol", "builds/main/missing.bin") is False


def test_upload_public_file_builds_command_and_surfaces_failure(
    tmp_path, monkeypatch: pytest.MonkeyPatch
) -> None:
    source = tmp_path / "qgc.bin"
    source.write_bytes(b"qgc")
    calls: list[list[str]] = []

    def run(command, **_kwargs):
        calls.append(command)
        return subprocess.CompletedProcess(command, 0, "", "")

    monkeypatch.setattr("common.proc.subprocess.run", run)
    aws.upload_public_file(source, "qgroundcontrol", "latest/qgc.bin")
    assert calls == [
        [
            "aws",
            "s3",
            "cp",
            str(source),
            "s3://qgroundcontrol/latest/qgc.bin",
            "--acl",
            "public-read",
        ]
    ]

    waits: list[float] = []
    monkeypatch.setattr("common.proc.time.sleep", waits.append)
    results = [(1, "Timed out waiting for first byte"), (0, "")]
    monkeypatch.setattr(
        "common.proc.subprocess.run",
        lambda command, **_kwargs: subprocess.CompletedProcess(
            command, results[0][0], "", results.pop(0)[1]
        ),
    )
    aws.upload_public_file(source, "qgroundcontrol", "latest/qgc.bin")
    assert not results
    assert len(waits) == 1

    monkeypatch.setattr(
        "common.proc.subprocess.run",
        lambda command, **_kwargs: subprocess.CompletedProcess(command, 1, "", "denied"),
    )
    with pytest.raises(RuntimeError, match="denied"):
        aws.upload_public_file(source, "qgroundcontrol", "latest/qgc.bin")
    assert len(waits) == 3

    with pytest.raises(ValueError, match="Artifact not found"):
        aws.upload_public_file(tmp_path / "missing.bin", "qgroundcontrol", "latest/missing.bin")
