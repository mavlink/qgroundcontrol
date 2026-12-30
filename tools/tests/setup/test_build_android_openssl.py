"""Tests for tools/setup/build_android_openssl.py and its CMake driver, AndroidOpenSSL.cmake."""

from __future__ import annotations

import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

import pytest
from setup import build_android_openssl as mod

from .._helpers import REPO_ROOT

# A stand-in release, so the CMake tests show the version comes from the build-config.json they are given.
VERSION = "3.99.0"


def _args(tmp_path: Path, *extra: str) -> list[str]:
    tarball, patch, ndk = tmp_path / "openssl.tar.gz", tmp_path / "ssl_3.patch", tmp_path / "ndk"
    return [
        "--version",
        VERSION,
        "--tarball",
        str(tarball),
        "--ndk",
        str(ndk),
        "--patch",
        str(patch),
        "--arch",
        "arm64",
        "--output",
        str(tmp_path / "cache/out"),
        "--build-dir",
        str(tmp_path / "build"),
        *extra,
    ]


def _write_inputs(tmp_path: Path) -> None:
    """A source tarball with headers and a header template, an empty patch, and a Linux NDK."""
    with tarfile.open(tmp_path / "openssl.tar.gz", "w:gz") as tar:
        header = f'# define OPENSSL_VERSION_STR "{VERSION}"\n'.encode()
        for name, data in (
            (f"openssl-{VERSION}/include/openssl/opensslv.h", header),
            (f"openssl-{VERSION}/include/openssl/configuration.h.in", b""),
            (f"openssl-{VERSION}/include/internal/private.h", b""),
        ):
            info = tarfile.TarInfo(name)
            info.size = len(data)
            tar.addfile(info, io.BytesIO(data))
    (tmp_path / "ssl_3.patch").write_bytes(b"")
    (tmp_path / "ndk/toolchains/llvm/prebuilt/linux-x86_64/bin").mkdir(parents=True)


def test_find_toolchain_returns_the_first_prebuilt_host(tmp_path: Path) -> None:
    for host in ("darwin-arm64", "darwin-x86_64"):
        (tmp_path / "toolchains/llvm/prebuilt" / host / "bin").mkdir(parents=True)
    assert mod.find_toolchain(tmp_path) == tmp_path / "toolchains/llvm/prebuilt/darwin-x86_64/bin"
    with pytest.raises(FileNotFoundError, match="No LLVM toolchain"):
        mod.find_toolchain(tmp_path / "empty")


def test_run_reports_the_output_of_a_failed_command(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    mod.run([sys.executable, "-c", "print('ok')"], cwd=tmp_path, env=dict(os.environ))
    with pytest.raises(subprocess.CalledProcessError) as failure:
        mod.run(
            [sys.executable, "-c", "print('boom'); raise SystemExit(3)"],
            cwd=tmp_path,
            env=dict(os.environ),
        )
    assert failure.value.returncode == 3
    assert "boom" in capsys.readouterr().err


@pytest.mark.parametrize(
    ("arch", "variant", "expected"),
    [
        (
            "arm64",
            "asm",
            [
                "shared",
                "android-arm64",
                "-U__ANDROID_API__",
                "-D__ANDROID_API__=28",
                "-Wl,-z,max-page-size=16384",
                "-Wl,-z,common-page-size=16384",
            ],
        ),
        (
            "x86",
            "no-asm",
            ["no-asm", "shared", "android-x86", "-U__ANDROID_API__", "-D__ANDROID_API__=28"],
        ),
    ],
)
def test_configure_params_page_aligns_only_64_bit_abis_that_need_it(
    arch: str, variant: str, expected: list[str]
) -> None:
    assert mod.configure_params(arch, variant, 28) == expected


@pytest.mark.parametrize("wrong", [("--variant", "fast"), ("--arch", "arm64-v8a")])
def test_parse_args_rejects_unknown_choices(tmp_path: Path, wrong: tuple[str, str]) -> None:
    with pytest.raises(SystemExit):
        mod.parse_args(_args(tmp_path, *wrong))


@pytest.mark.parametrize("missing", ["openssl.tar.gz", "ssl_3.patch", "ndk"])
def test_main_rejects_missing_inputs(tmp_path: Path, missing: str) -> None:
    _write_inputs(tmp_path)
    path = tmp_path / missing
    if path.is_dir():
        shutil.rmtree(path)
    else:
        path.unlink()
    assert mod.main(_args(tmp_path)) == 1
    assert not (tmp_path / "build").exists()


def _libcrypto(version: str) -> bytes:
    return f"\x7fELF\0OpenSSL {version} 29 Sep 2026\0".encode()


@pytest.fixture
def commands(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> list[list[str]]:
    """Valid inputs, and a build that only writes its libraries; the commands it was asked to run."""
    _write_inputs(tmp_path)
    ran: list[list[str]] = []

    def fake_run(cmd: list[str], cwd: Path, env: dict[str, str], stdin: int | None = None) -> None:
        ran.append(cmd)
        if cmd[-1] == "build_libs":
            (cwd / "libcrypto_3.so").write_bytes(_libcrypto(VERSION))
            (cwd / "libssl_3.so").touch()

    monkeypatch.setattr(mod, "run", fake_run)
    return ran


def test_main_publishes_the_libraries_with_their_own_headers(
    tmp_path: Path, commands: list[list[str]]
) -> None:
    for stale in ("build", "cache/out"):
        (tmp_path / stale).mkdir(parents=True)
        (tmp_path / stale / "stale").touch()

    assert mod.main(_args(tmp_path, "--variant", "no-asm", "--api", "28")) == 0

    assert [c[0] for c in commands] == ["patch", "./Configure", "make", "make", "llvm-strip"]
    assert commands[1][1:] == mod.configure_params("arm64", "no-asm", 28)
    output = tmp_path / "cache/out"
    assert sorted(p.relative_to(output).as_posix() for p in output.rglob("*") if p.is_file()) == [
        "include/openssl/opensslv.h",
        "libcrypto_3.so",
        "libssl_3.so",
    ]
    assert list(output.parent.iterdir()) == [output]
    assert not (tmp_path / "build").exists()


@pytest.mark.parametrize(
    ("built", "problem"),
    [
        ({"libcrypto_3.so": _libcrypto("3.1.8")}, f"libcrypto_3.so is not OpenSSL {VERSION}"),
        # A longer version number is another release.
        ({"libcrypto_3.so": _libcrypto(f"{VERSION}1")}, f"libcrypto_3.so is not OpenSSL {VERSION}"),
        ({"include/openssl/opensslv.h": b'"3.1.8"'}, f"opensslv.h is not from OpenSSL {VERSION}"),
        ({"libssl_3.so": None}, "libssl_3.so"),
    ],
)
def test_main_publishes_nothing_from_a_wrong_build(
    tmp_path: Path,
    commands: list[list[str]],
    monkeypatch: pytest.MonkeyPatch,
    capsys: pytest.CaptureFixture[str],
    built: dict[str, bytes | None],
    problem: str,
) -> None:
    fake_run = mod.run

    def wrong_run(cmd: list[str], cwd: Path, env: dict[str, str], stdin: int | None = None) -> None:
        fake_run(cmd, cwd=cwd, env=env, stdin=stdin)
        if cmd[-1] == "build_libs":
            for name, content in built.items():
                (cwd / name).unlink()
                if content is not None:
                    (cwd / name).write_bytes(content)

    monkeypatch.setattr(mod, "run", wrong_run)

    assert mod.main(_args(tmp_path)) == 1

    assert problem in "".join(capsys.readouterr())
    assert list((tmp_path / "cache").iterdir()) == []


def test_publish_keeps_a_complete_directory_that_another_configure_built(
    tmp_path: Path, commands: list[list[str]]
) -> None:
    assert mod.main(_args(tmp_path)) == 0
    marker = tmp_path / "cache/out/theirs"
    marker.touch()

    assert mod.main(_args(tmp_path)) == 0

    assert marker.exists()


# AndroidOpenSSL.cmake run in script mode with its downloads, CPM, and the build stubbed out. The build writes the
# files that the real one does. Script mode has no targets, so those commands are stubs too.
_CMAKE_STUBS = """\
function(qgc_resilient_download)
    cmake_parse_arguments(ARG "" "FILENAME;DESTINATION_DIR;RESULT_VAR" "" ${ARGN})
    set(${ARG_RESULT_VAR} "${ARG_DESTINATION_DIR}/${ARG_FILENAME}" PARENT_SCOPE)
endfunction()
macro(CPMAddPackage)
endmacro()
macro(qgc_require_cpm_added)
endmacro()
function(execute_process)
    cmake_parse_arguments(ARG "" "RESULT_VARIABLE" "COMMAND" ${ARGN})
    cmake_parse_arguments(BUILD "" "--arch;--variant;--output" "" ${ARG_COMMAND})
    file(APPEND "${QGC_TEST_LOG}" "build ${BUILD_--arch} ${BUILD_--variant}\\n")
    foreach(file IN ITEMS libcrypto_3.so libssl_3.so include/openssl/opensslv.h)
        file(WRITE "${BUILD_--output}/${file}" "")
    endforeach()
    set(${ARG_RESULT_VARIABLE} 0 PARENT_SCOPE)
endfunction()
function(add_library)
endfunction()
function(target_link_libraries)
endfunction()
function(set_target_properties target)
    cmake_parse_arguments(ARG "" "IMPORTED_LOCATION;INTERFACE_INCLUDE_DIRECTORIES" "" ${ARGN})
    file(APPEND "${QGC_TEST_LOG}" "link ${ARG_IMPORTED_LOCATION}\\ninclude ${ARG_INTERFACE_INCLUDE_DIRECTORIES}\\n")
endfunction()
function(set_property)
    cmake_parse_arguments(ARG "" "" "QT_ANDROID_EXTRA_LIBS" ${ARGN})
    file(APPEND "${QGC_TEST_LOG}" "package ${ARG_QT_ANDROID_EXTRA_LIBS}\\n")
endfunction()
"""


class OpenSSLBuild:
    """Runs AndroidOpenSSL.cmake against one download cache."""

    def __init__(self, root: Path) -> None:
        self.root = root
        self.cache = root / "CPM"
        self.version = VERSION
        self.sha256 = "0" * 64
        self.min_sdk = "28"
        self.patch = root / "android_openssl/ssl_3.patch"
        self.ndk = root / "ndk/source.properties"
        for path, content in (
            (root / "stubs/Download.cmake", _CMAKE_STUBS),
            (self.patch, "patch"),
            (self.ndk, "Pkg.Desc = Android NDK\nPkg.Revision = 27.2.1\n"),
        ):
            path.parent.mkdir()
            path.write_text(content, encoding="utf-8")

    def configure(self, abi: str = "arm64-v8a", *others: str, build_type: str = "Release") -> str:
        """Configure for *abi*, with sub-builds for *others*; return the builds it ran, as "<arch> <variant>"."""
        log = self.root / "commands.log"
        log.write_text("", encoding="utf-8")
        pins = {"android": {"openssl_version": self.version, "openssl_sha256": self.sha256}}
        subprocess.run(
            [
                "cmake",
                f"-DQGC_BUILD_CONFIG_CONTENT={json.dumps(pins)}",
                f"-DCMAKE_MODULE_PATH={(self.root / 'stubs').as_posix()}",
                f"-DCMAKE_BUILD_TYPE={build_type}",
                f"-DCMAKE_ANDROID_ARCH_ABI={abi}",
                f"-DCMAKE_ANDROID_NDK={self.ndk.parent.as_posix()}",
                f"-DQT_ANDROID_ABIS={';'.join((abi, *others)) if others else ''}",
                f"-DCPM_SOURCE_CACHE={self.cache.as_posix()}",
                f"-Dandroid_openssl_SOURCE_DIR={self.patch.parent.as_posix()}",
                f"-DQGC_TEST_LOG={log.as_posix()}",
                "-DPython3_EXECUTABLE=python3",
                f"-DQGC_QT_ANDROID_MIN_SDK_VERSION={self.min_sdk}",
                "-P",
                str(REPO_ROOT / "cmake/modules/AndroidOpenSSL.cmake"),
            ],
            cwd=self.root,
            check=True,
            capture_output=True,
            text=True,
        )
        lines = [line.split(" ", 1) for line in log.read_text(encoding="utf-8").splitlines()]
        self.used = {kind: value for kind, value in lines if kind != "build"}
        return ", ".join(value for kind, value in lines if kind == "build")

    @property
    def used_directory(self) -> Path:
        """The one directory that the last configure linked, packaged, and took headers from."""
        directory = Path(self.used["include"]).parent
        assert self.used["link"] == f"{directory.as_posix()}/libssl_3.so"
        assert self.used["package"].split(";") == [
            f"{directory.as_posix()}/libcrypto_3.so",
            f"{directory.as_posix()}/libssl_3.so",
        ]
        return directory


@pytest.fixture
def openssl(tmp_path: Path) -> OpenSSLBuild:
    return OpenSSLBuild(tmp_path)


@pytest.mark.parametrize(
    ("build_type", "variant"),
    [("Debug", "no-asm"), ("Release", "asm"), ("RelWithDebInfo", "asm")],
)
def test_cmake_builds_and_uses_the_variant_of_the_build_type(
    openssl: OpenSSLBuild, build_type: str, variant: str
) -> None:
    assert openssl.configure(build_type=build_type) == f"arm64 {variant}"
    assert openssl.used_directory.parent == openssl.cache / "openssl-android"
    assert openssl.used_directory.name.startswith(f"{VERSION}-arm64-v8a-{variant}-")
    assert openssl.configure(build_type=build_type) == ""


def test_cmake_leaves_the_downloaded_package_unchanged(openssl: OpenSSLBuild) -> None:
    legacy = openssl.patch.parent / "ssl_1.patch"
    legacy.write_text("legacy")
    openssl.configure()
    assert legacy.read_text() == "legacy"
    assert openssl.patch.read_text() == "patch"


def test_cmake_builds_every_abi_once_for_the_sub_builds(openssl: OpenSSLBuild) -> None:
    assert openssl.configure("arm64-v8a", "armeabi-v7a", "x86_64", "x86") == (
        "arm64 asm, arm asm, x86_64 asm, x86 asm"
    )
    assert openssl.configure("armeabi-v7a") == ""
    assert "-armeabi-v7a-" in openssl.used_directory.name


def test_cmake_builds_a_second_abi_after_the_first_is_upgraded(openssl: OpenSSLBuild) -> None:
    openssl.version = "3.98.0"
    openssl.configure("arm64-v8a", "x86_64")
    openssl.version = VERSION

    assert openssl.configure("arm64-v8a") == "arm64 asm"
    assert openssl.configure("x86_64") == "x86_64 asm"
    assert openssl.used_directory.name.startswith(f"{VERSION}-x86_64-")


@pytest.mark.parametrize("missing", ["libcrypto_3.so", "libssl_3.so", "include/openssl/opensslv.h"])
def test_cmake_rebuilds_only_the_abi_that_misses_a_file(
    openssl: OpenSSLBuild, missing: str
) -> None:
    openssl.configure("arm64-v8a", "x86_64")
    (openssl.used_directory / missing).unlink()

    assert openssl.configure("arm64-v8a", "x86_64") == "arm64 asm"


def test_cmake_repairs_a_changed_library_in_the_shared_cache(openssl: OpenSSLBuild) -> None:
    openssl.configure()
    (openssl.used_directory / "libssl_3.so").write_bytes(b"corrupt")
    assert openssl.configure() == "arm64 asm"
    assert openssl.configure() == ""


@pytest.mark.parametrize("changed", ["sha256", "min_sdk", "patch", "ndk"])
def test_cmake_rebuilds_when_an_input_changes(openssl: OpenSSLBuild, changed: str) -> None:
    openssl.configure()
    before = openssl.used_directory
    match changed:
        case "sha256":
            openssl.sha256 = "1" * 64
        case "min_sdk":
            openssl.min_sdk = "29"
        case "patch":
            openssl.patch.write_text("another patch", encoding="utf-8")
        case "ndk":
            openssl.ndk.write_text("Pkg.Revision = 30.0.1\n", encoding="utf-8")

    assert openssl.configure() == "arm64 asm"
    assert openssl.used_directory != before
