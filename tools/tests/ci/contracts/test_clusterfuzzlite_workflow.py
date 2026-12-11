"""Fuzzing configuration and PR execution contracts."""

import re
import subprocess
import sys

import pytest

from ..._helpers import REPO_ROOT, load_script, load_workflow
from .._workflows import path_filter_covers


def test_every_file_the_fuzzing_image_copies_triggers_the_workflow() -> None:
    dockerfile = (REPO_ROOT / ".clusterfuzzlite/Dockerfile").read_text(encoding="utf-8")
    sources = [
        source
        for line in re.findall(r"^COPY (?!--from=)(.+)$", dockerfile, re.MULTILINE)
        for source in line.split()[:-1]
    ]
    assert sources
    paths = load_workflow("clusterfuzzlite.yml")["on"]["pull_request"]["paths"]
    for source in sources:
        assert path_filter_covers(source, paths), source


@pytest.mark.parametrize("multiline", [False, True])
@pytest.mark.parametrize(
    ("key", "helper"),
    [
        ("GIT_REPO", False),
        ("GIT_TAG", False),
        ("GIT_TAG", True),
        ("DIALECT", False),
        ("VERSION", False),
    ],
)
def test_mavlink_defaults_survive_cmake_formatting(tmp_path, multiline, key, helper):
    value = "https://example.com/mavlink.git" if key == "GIT_REPO" else "test-value"
    separator = "\n    " if multiline else " "
    config = tmp_path / "CustomOptions.cmake"
    declaration = (
        f'qgc_set_mavlink_git_tag_default({separator}"{value}"{separator})\n'
        if helper
        else f'set(QGC_MAVLINK_{key}{separator}"{value}"{separator}CACHE STRING "Description")\n'
    )
    config.write_text(f'# set(QGC_MAVLINK_{key} "ignored-comment")\n{declaration}')
    result = subprocess.run(
        [
            sys.executable,
            str(REPO_ROOT / ".clusterfuzzlite/read_mavlink_config.py"),
            str(config),
            key,
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    assert result.stdout.strip() == value


def test_mavlink_tag_default_is_readable_from_project_config():
    result = subprocess.run(
        [
            sys.executable,
            str(REPO_ROOT / ".clusterfuzzlite/read_mavlink_config.py"),
            str(REPO_ROOT / "cmake/CustomOptions.cmake"),
            "GIT_TAG",
        ],
        capture_output=True,
        text=True,
        check=True,
    )
    assert result.stdout.strip()


@pytest.mark.parametrize(
    ("key", "defaults"),
    [
        ("DIALECT", ""),
        ("DIALECT", 'set(QGC_MAVLINK_DIALECT "")'),
        ("DIALECT", 'set(QGC_MAVLINK_DIALECT "all")\n' * 2),
        ("GIT_TAG", 'qgc_set_mavlink_git_tag_default("")'),
        ("GIT_TAG", 'qgc_set_mavlink_git_tag_default("a")\n' * 2),
        ("GIT_TAG", 'set(QGC_MAVLINK_GIT_TAG "a")\nqgc_set_mavlink_git_tag_default("b")'),
    ],
)
def test_mavlink_defaults_reject_missing_empty_or_ambiguous_values(tmp_path, key, defaults):
    config = tmp_path / "CustomOptions.cmake"
    config.write_text(defaults)
    result = subprocess.run(
        [
            sys.executable,
            str(REPO_ROOT / ".clusterfuzzlite/read_mavlink_config.py"),
            str(config),
            key,
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode != 0
    assert "Expected one nonempty quoted default" in result.stderr
    assert not result.stdout


def test_python_fuzzer_build_preserves_flags_and_packages_seed(tmp_path, monkeypatch):
    import zipfile
    from pathlib import Path

    monkeypatch.syspath_prepend(str(REPO_ROOT / ".clusterfuzzlite"))
    module = load_script(".clusterfuzzlite/build.py")
    source, work, output = (tmp_path / name for name in ("source tree", "work", "output"))
    for path in (
        source / "qgroundcontrol/cmake",
        source / "qgroundcontrol/test/Fuzz",
        work,
        output,
    ):
        path.mkdir(parents=True)
    (source / "qgroundcontrol/cmake/CustomOptions.cmake").write_text(
        'set(QGC_MAVLINK_DIALECT "all")\nset(QGC_MAVLINK_VERSION "2.0")\n'
    )
    (source / "qgroundcontrol/test/Fuzz/MAVLinkParserFuzzer.dict").write_text('"heartbeat"\n')
    for key, value in {
        "SRC": str(source),
        "WORK": str(work),
        "OUT": str(output),
        "CXX": "clang++",
        "CXXFLAGS": '-O1 -DNAME="with spaces"',
        "LIB_FUZZING_ENGINE": '"/engine path/libFuzzer.a"',
    }.items():
        monkeypatch.setenv(key, value)
    calls = []

    def run(command, **kwargs):
        calls.append((command, kwargs))
        if command[0] == str(work / "mavlink_seed_generator"):
            Path(command[-1]).write_bytes(b"heartbeat packet")

    monkeypatch.setattr(module.subprocess, "run", run)
    module.build()
    assert "-DNAME=with spaces" in calls[1][0]
    assert "/engine path/libFuzzer.a" in calls[1][0]
    assert "/engine path/libFuzzer.a" not in calls[2][0]
    assert calls[0][1]["env"]["PYTHONPATH"] == str(source / "mavlink")
    with zipfile.ZipFile(output / "mavlink_parser_fuzzer_seed_corpus.zip") as archive:
        assert archive.namelist() == ["heartbeat"]
        assert archive.read("heartbeat") == b"heartbeat packet"
