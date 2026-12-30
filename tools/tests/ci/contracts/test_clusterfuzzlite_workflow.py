"""Fuzzing configuration and PR execution contracts."""

import re
import subprocess
import sys

import pytest

from ..._helpers import REPO_ROOT, load_script, load_workflow
from .._workflows import path_filter_covers


def _copied_sources() -> list[str]:
    dockerfile = (REPO_ROOT / ".clusterfuzzlite/Dockerfile").read_text(encoding="utf-8")
    return [
        source
        for line in re.findall(r"^COPY (?!--from=)(.+)$", dockerfile, re.MULTILINE)
        for source in line.split()[:-1]
    ]


def test_the_fuzzing_image_copies_every_module_its_project_includes() -> None:
    project = REPO_ROOT / "test/Utilities/Compression/Fuzz/Standalone/CMakeLists.txt"
    modules = re.findall(r"^include\((\w+)\)$", project.read_text(encoding="utf-8"), re.MULTILINE)
    assert modules
    copied = _copied_sources()
    for module in modules:
        paths = {f"cmake/{module}.cmake", f"cmake/modules/{module}.cmake"}
        assert paths.intersection(copied), module


@pytest.mark.parametrize(
    "project", ["test/GPS/Standalone", "test/Utilities/Compression/Fuzz/Standalone"]
)
def test_the_fuzzing_image_copies_every_library_its_projects_build(project) -> None:
    text = (REPO_ROOT / project / "CMakeLists.txt").read_text(encoding="utf-8")
    loop = re.search(
        r"foreach\(\s*directory\s([^)]+)\).+?"
        r'add_subdirectory\("\$\{QGC_SOURCE_ROOT\}/([^"]+)\$\{directory\}"',
        text,
        re.DOTALL,
    )
    assert loop
    copied = _copied_sources()
    for directory in loop[1].split():
        assert f"{loop[2]}{directory}" in copied, directory


def test_every_file_the_fuzzing_image_copies_triggers_the_workflow() -> None:
    sources = _copied_sources()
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
        f'qgc_set_cache_default(QGC_MAVLINK_{key}{separator}"{value}"{separator}"Description")\n'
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
        ("GIT_TAG", 'qgc_set_cache_default(QGC_MAVLINK_GIT_TAG "")'),
        ("GIT_TAG", 'qgc_set_cache_default(QGC_MAVLINK_GIT_TAG "a")\n' * 2),
        (
            "GIT_TAG",
            'set(QGC_MAVLINK_GIT_TAG "a")\nqgc_set_cache_default(QGC_MAVLINK_GIT_TAG "b")',
        ),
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
    module.build_mavlink(source, work, output)
    assert "-DNAME=with spaces" in calls[1][0]
    assert "/engine path/libFuzzer.a" in calls[1][0]
    assert "/engine path/libFuzzer.a" not in calls[2][0]
    assert calls[0][1]["env"]["PYTHONPATH"] == str(source / "mavlink")
    with zipfile.ZipFile(output / "mavlink_parser_fuzzer_seed_corpus.zip") as archive:
        assert archive.namelist() == ["mavlink-corpus-heartbeat"]
        assert archive.read("mavlink-corpus-heartbeat") == b"heartbeat packet"


COMPRESSION_FUZZERS = ("qgc_compression_stream_fuzzer", "qgc_compression_extraction_fuzzer")
GPS_FUZZERS = ("QGCGPSProtocolFuzz", "QGCRTCMMsmFuzz", "ntrip_http_decoder_fuzzer")


@pytest.mark.parametrize(
    ("part", "fuzzers", "seeded"),
    [
        ("compression", COMPRESSION_FUZZERS, COMPRESSION_FUZZERS),
        ("gps", GPS_FUZZERS, GPS_FUZZERS[:1]),
    ],
)
def test_fuzzers_ship_the_libraries_the_runner_lacks(tmp_path, monkeypatch, part, fuzzers, seeded):
    from pathlib import Path

    monkeypatch.syspath_prepend(str(REPO_ROOT / ".clusterfuzzlite"))
    module = load_script(".clusterfuzzlite/build.py")
    source, work, output, qt = (tmp_path / name for name in ("source", "work", "output", "qt"))
    dictionaries = source / "qgroundcontrol/test/GPS/NTRIP/HTTP/Fuzz"
    seeds = [work / "gps/ProtocolFuzz" / name for name in ("corpus", "fixture-seeds")]
    for path in (work / part / "bin", output, qt / "lib", dictionaries, *seeds):
        path.mkdir(parents=True)
    (dictionaries / "NTRIPHttpDecoderFuzzer.dict").write_text('"ICY 200 OK"\n')
    for path in seeds:
        (path / "seed").write_bytes(b"seed")
    build = getattr(module, f"build_{part}")
    for name in fuzzers:
        (work / part / "bin" / name).write_bytes(b"fuzzer")
    qt_core = qt / "lib/libQt6Core.so.6"
    qt_core.write_bytes(b"Qt")
    monkeypatch.setenv("QT_ROOT_DIR", str(qt))
    monkeypatch.setenv("CXXFLAGS", "-O1 -stdlib=libc++")
    loaded = (
        f"\tlibQt6Core.so.6 => {qt_core} (0x1)\n"
        "\tlibstdc++.so.6 => /runner/libstdc++.so.6 (0x2)\n"
        "\t/lib64/ld-linux-x86-64.so.2 (0x3)\n"
    )
    configure_flags = []

    def run(command, **kwargs):
        if command[:2] == ["cmake", "-S"]:
            configure_flags.append(kwargs["env"]["CXXFLAGS"])
        elif "--write-corpus" in command:
            corpus = Path(command[-1])
            corpus.mkdir(exist_ok=True)
            (corpus / "seed").write_bytes(b"seed")
        return subprocess.CompletedProcess(command, 0, stdout=loaded)

    monkeypatch.setattr(module.subprocess, "run", run)
    build(source, work, output)

    # Qt is built with libstdc++
    assert configure_flags == ["-O1"]
    assert [path.name for path in (output / "lib").iterdir()] == ["libQt6Core.so.6"]
    for name in fuzzers:
        for suffix in ("", ".options"):
            assert (output / f"{name}{suffix}").is_file()
        assert (output / f"{name}_seed_corpus.zip").is_file() == (name in seeded)

    loaded += "\tlibglib-2.0.so.0 => not found\n"
    with pytest.raises(ValueError, match="libglib"):
        build(source, work, output)
