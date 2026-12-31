"""Exercise deployment orchestration without containers, VMs, or system mutations."""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest
from qgc_tools.configure_inputs import SYSROOT_PACKAGE_LIST

from .._helpers import REPO_ROOT, completed, load_script


@pytest.fixture
def module(monkeypatch):
    monkeypatch.syspath_prepend(str(REPO_ROOT / "deploy/docker"))
    return load_script


@pytest.mark.parametrize("variant", ["ubuntu", "fedora", "aarch64", "android"])
def test_docker_cli_uses_variants_without_shell_evaluation(tmp_path, variant):
    binary = tmp_path / "docker"
    binary.write_text(
        f"#!{sys.executable}\nimport json, os, sys\n"
        "with open(os.environ['COMMAND_LOG'], 'a') as stream:\n"
        "    stream.write(json.dumps(sys.argv[1:]) + '\\n')\n"
    )
    binary.chmod(0o755)
    log = tmp_path / "commands"
    subprocess.run(
        [sys.executable, str(REPO_ROOT / "deploy/docker/run_docker.py"), "build", variant],
        env={
            **os.environ,
            "PATH": str(tmp_path),
            "COMMAND_LOG": str(log),
            "BUILD_DIR": str(tmp_path / "output with spaces"),
        },
        check=True,
    )
    build, run = [json.loads(line) for line in log.read_text().splitlines()]
    variants = json.loads((REPO_ROOT / "deploy/docker/variants.json").read_text())["variants"]
    config = next(item for item in variants if item["id"] == variant)
    assert build[build.index("--target") + 1] == config["target"]
    for key, value in config["build_args"].items():
        assert f"{key}={value}" in build
    # The build needs no FUSE device or added capability: packaging runs with APPIMAGE_EXTRACT_AND_RUN.
    assert not {"--privileged", "--cap-add", "--device", "--security-opt"} & set(run)
    assert run[run.index("--user") + 1] == f"{os.getuid()}:{os.getgid()}"
    assert f"{tmp_path / 'output with spaces'}:/project/build" in run
    assert run[-2:] == [config["image"], "Release"]


@pytest.mark.parametrize("target", ["native", "android", "cross"])
@pytest.mark.parametrize("build_type", ["Release", "Debug", "RelWithDebInfo", "MinSizeRel"])
def test_container_entrypoint_builds_the_selected_target(module, monkeypatch, target, build_type):
    script = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("APPIMAGE_EXTRACT_AND_RUN", "")
    for name in ("ANDROID_SDK_ROOT", "SYSROOT", "CLEAN_BUILD", "JOBS"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("QT_HOST_PATH", "/host")
    monkeypatch.setenv("QT_ROOT_DIR", "/target")
    monkeypatch.setenv("GSTREAMER_ROOT_DIR", "/gstreamer")
    if target == "android":
        for name in ("ANDROID_SDK_ROOT", "ANDROID_NDK_ROOT", "QT_ROOT_DIR_ARM64"):
            monkeypatch.setenv(name, f"/{name}")
        monkeypatch.setenv("ANDROID_PLATFORM", "35")
        monkeypatch.setenv("ANDROID_MIN_SDK", "28")
    if target == "cross":
        monkeypatch.setenv("SYSROOT", "/sysroot")
        monkeypatch.setattr(Path, "is_file", lambda self: True)
    monkeypatch.setenv("JOBS", "3")
    calls = []
    monkeypatch.setattr(
        script.subprocess, "run", lambda command, **kwargs: calls.append(command) or completed()
    )
    script.build(build_type)
    configure, build, stats = calls[:3]
    assert "--show-stats" in stats  # packaging would replace the build that moccache reports
    assert "-DPython3_EXECUTABLE=/opt/qgc-venv/bin/python" in configure
    assert build[-2:] == ["--parallel", "3"]
    assert build[build.index("--config") + 1] == build_type
    assert os.environ["APPIMAGE_EXTRACT_AND_RUN"] == "1"
    assert any("qgc-package" in call for call in calls) == (target == "native")
    assert any("--install" in call for call in calls) == (target != "android")
    assert ("-DGStreamer_ROOT_DIR=/gstreamer" in configure) == (target == "native")
    if target == "android":
        assert "-DQT_ANDROID_SIGN_APK=OFF" in configure
        assert ("--preset" in configure) == (build_type in ("Release", "Debug"))
    elif target == "cross":
        assert "-DQGC_AARCH64_SYSROOT=/sysroot" in configure
        assert "-DQGC_CREATE_APPIMAGE=OFF" in configure
    else:
        assert ("--preset" in configure) == (build_type != "MinSizeRel")


def test_sysroot_sources_are_idempotent_and_pin_each_deb822_stanza(module, tmp_path):
    script = module("deploy/docker/install_sysroot_aarch64.py")
    sources = tmp_path / "sources.list.d"
    sources.mkdir()
    legacy = tmp_path / "sources.list"
    legacy.write_text("deb https://example.org noble main\n# untouched\n")
    modern = sources / "ubuntu.sources"
    modern.write_text(
        "Types: deb\nArchitectures: amd64\nURIs: https://one\n\nTypes: deb-src\nURIs: https://two\n"
    )
    script.configure_sources(tmp_path, "noble", "https://ports.example.org/ubuntu")
    first = {
        path: path.read_text() for path in (legacy, modern, sources / "ubuntu-arm64-ports.list")
    }
    script.configure_sources(tmp_path, "noble", "https://ports.example.org/ubuntu")
    assert first == {path: path.read_text() for path in first}
    assert "deb [arch=amd64] https://example.org" in first[legacy]
    assert first[modern].count("Architectures: amd64") == 2
    assert first[sources / "ubuntu-arm64-ports.list"].count("[arch=arm64]") == 3
    assert script.arm64_closure(
        "libc6:arm64\n  Depends: other:arm64\n<virtual:arm64>\nlibc6:arm64\nother:arm64\n"
    ) == ["libc6:arm64", "other:arm64"]
    with pytest.raises(ValueError):
        script.configure_sources(tmp_path, "noble\ninjected", "https://ports.example.org")


def test_sysroot_packages_come_only_from_the_cross_arm64_category(module, monkeypatch, tmp_path):
    script = module("deploy/docker/install_sysroot_aarch64.py")
    commands = []

    def run(command, **kwargs):
        commands.append(command)
        stdout = {"dpkg": "arm64\n", "apt-cache": "libfoo-dev:arm64\n"}.get(command[0], "")
        if "--print-packages" in command:
            stdout = "libfoo-dev libbar\n"
        return completed(stdout)

    def download(command, **kwargs):
        commands.append(command)
        if "download" in command:
            (Path(kwargs["cwd"]) / "libfoo-dev.deb").touch()

    monkeypatch.setattr(script.os, "getuid", lambda: 0, raising=False)
    monkeypatch.setattr(script.shutil, "which", lambda name: f"/usr/bin/{name}")
    monkeypatch.setattr(script.subprocess, "run", run)
    monkeypatch.setattr(script, "run_with_retry", download)
    monkeypatch.setattr(script, "configure_sources", lambda *args: None)
    for name in ("UBUNTU_SUITE", "MIRROR", "INSTALL_DEPS"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("DEBIAN_FRONTEND", "")
    monkeypatch.setenv("SYSROOT", str(tmp_path / "sysroot"))
    script.install()
    (query,) = (command for command in commands if "--print-packages" in command)
    assert query[query.index("--category") + 1] == "cross_arm64"
    (depends,) = (command for command in commands if command[0] == "apt-cache")
    assert [arg for arg in depends if ":" in arg] == ["libfoo-dev:arm64", "libbar:arm64"]
    assert (tmp_path / "sysroot" / SYSROOT_PACKAGE_LIST).read_text() == "libfoo-dev.deb\n"


def test_missing_container_sdk_stops_before_building(module, monkeypatch):
    script = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("ANDROID_SDK_ROOT", "/android")
    monkeypatch.delenv("QT_HOST_PATH", raising=False)
    calls = []
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    monkeypatch.setattr(script, "initialize_caches", lambda _: None)
    monkeypatch.setattr(script, "write_performance_report", lambda *args: None)
    assert script.main(["Release"]) == 1
    assert not calls


def test_ios_compiler_failure_keeps_metadata_and_cleans_temporary_files(
    module, monkeypatch, tmp_path
):
    script = module("deploy/ios/prepare_bundle.py")
    bundle = tmp_path / "Application.app"
    bundle.mkdir()
    info = bundle / "Info.plist"
    info.write_bytes(b"original metadata")

    def fail(command, **kwargs):
        raise subprocess.CalledProcessError(1, command)

    monkeypatch.setattr(script.subprocess, "run", fail)
    assert script.main([str(bundle), "17.0", "iphoneos"]) == 1
    assert info.read_bytes() == b"original metadata"
    assert list(bundle.iterdir()) == [info]


@pytest.mark.parametrize("suffix", [".deb", ".rpm", ".pkg.tar.zst"])
def test_native_package_uninstalls_after_failed_smoke_test(module, monkeypatch, tmp_path, suffix):
    script = module("tools/ci/packaging/validate_native_package.py")
    package = tmp_path / f"qgroundcontrol{suffix}"
    package.touch()
    calls = []

    def run(command, **kwargs):
        calls.append(command)
        if command[0] == "/usr/bin/QGroundControl":
            raise subprocess.TimeoutExpired(command, 30)
        return subprocess.CompletedProcess(command, 0, "")

    monkeypatch.setattr(script, "inspect_package", lambda path: ("qgroundcontrol", "5.0.0", []))
    monkeypatch.setattr(script.subprocess, "run", run)
    monkeypatch.setattr(script.os, "access", lambda *args: True)
    monkeypatch.setattr(Path, "is_symlink", lambda self: True)
    assert script.main(["--install", str(package)]) == 1
    assert (
        calls[-1]
        == {
            ".deb": ["apt-get", "remove", "-y", "qgroundcontrol"],
            ".rpm": ["dnf", "remove", "-y", "qgroundcontrol"],
            ".pkg.tar.zst": ["pacman", "-R", "--noconfirm", "qgroundcontrol"],
        }[suffix]
    )


@pytest.mark.parametrize(
    ("build_type", "preset"),
    [
        ("Release", "Linux"),
        ("Debug", "Linux-debug"),
        ("RelWithDebInfo", "Linux-relwithdebinfo"),
        ("MinSizeRel", None),
    ],
)
def test_provisioned_vm_build_reuses_environment(module, tmp_path, monkeypatch, build_type, preset):
    script = module("deploy/multipass/build_in_vm.py")
    monkeypatch.chdir(tmp_path)
    monkeypatch.setenv("BUILD_DIR", str(tmp_path))
    monkeypatch.setenv("QT_OUT", str(tmp_path / "Qt"))
    monkeypatch.setenv("QGC_PYTHON_ENV", "/opt/qgc-venv")
    monkeypatch.setenv("BUILD_TYPE", build_type)
    monkeypatch.setattr(Path, "home", lambda: tmp_path)
    artifact = tmp_path / "QGroundControl.AppImage"
    artifact.touch()
    calls = []
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    assert script.main(["--skip-dependencies"]) == 0
    assert calls[0][0] == "/opt/qgc-venv/bin/python"
    assert "tools/setup/install_qt.py" in calls[0]
    assert not any(
        "tools/setup/install_python.py" in call or "tools/setup/install_dependencies" in call
        for call in calls
    )
    configure = next(call for call in calls if "-S" in call)
    assert configure[0].endswith("/gcc_64/bin/qt-cmake")
    assert configure[configure.index("-B") + 1] == str(tmp_path)
    if preset:
        assert configure[1:3] == ["--preset", preset]
        assert "-G" not in configure
    else:
        assert configure[1:4] == ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=MinSizeRel"]
    assert (tmp_path / "qgc-appimage-path").read_text().strip() == str(artifact)


@pytest.mark.parametrize("ci", [False, True])
def test_vagrant_provisions_as_root_and_builds_as_user(module, tmp_path, monkeypatch, ci):
    script = module("deploy/vagrant/provision.py")
    monkeypatch.setenv("QGC_CI", "1" if ci else "")
    monkeypatch.setenv("QGC_SOURCE_DIR", str(tmp_path))
    monkeypatch.setenv("QT_OUT", "/home/vagrant/Qt with spaces")
    monkeypatch.setattr(Path, "read_text", lambda self: "#user_allow_other\n")
    monkeypatch.setattr(Path, "write_text", lambda self, text: len(text))
    monkeypatch.setattr(Path, "exists", lambda self: True)
    calls = []
    monkeypatch.setattr(
        script.subprocess, "run", lambda command, **kwargs: calls.append((command, kwargs))
    )
    script.provision()
    commands = [command for command, _ in calls]
    build = next(command for command in commands if "--skip-dependencies" in command)
    assert build[:4] == ["runuser", "-u", "vagrant", "--"]
    assert str(tmp_path.resolve() / "deploy/multipass/build_in_vm.py") in build
    assert "QT_OUT=/home/vagrant/Qt with spaces" in build
    assert "BUILD_DIR=/home/vagrant/shadow_build" in build
    install = next(
        command for command in commands if command[0] == "apt-get" and "install" in command
    )
    assert ("xubuntu-desktop" in install) == (not ci)
    assert any("rsync" in command and command[0] == "runuser" for command in commands) == (not ci)
    assert not any("su" in command or "-c" in command for command in commands)
    assert calls[0][1]["env"]["DEBIAN_FRONTEND"] == "noninteractive"
    # uv installs the environment's Python outside root's home, where the vagrant user can run it.
    setup, setup_options = next(
        call
        for call in calls
        if str(tmp_path.resolve() / "tools/setup/install_python.py") in call[0]
    )
    assert "--python" not in setup
    assert setup_options["env"]["UV_PYTHON_INSTALL_DIR"] == "/opt/qgc-python"


@pytest.mark.parametrize("target", ["native", "cross", "android"])
def test_container_compiler_fingerprint_tracks_toolchain(module, monkeypatch, target):
    script = module("deploy/docker/entrypoint.py")
    for name in ("ANDROID_SDK_ROOT", "SYSROOT", "CC", "CXX"):
        monkeypatch.delenv(name, raising=False)
    if target == "cross":
        monkeypatch.setenv("SYSROOT", "/sysroot")
    if target == "android":
        monkeypatch.setenv("ANDROID_SDK_ROOT", "/sdk")
        monkeypatch.setenv("ANDROID_NDK_ROOT", "/ndk")
    calls = []
    version = "one"

    def run(command, **kwargs):
        calls.append(command)
        return subprocess.CompletedProcess(command, 0, " ".join(command) + version)

    monkeypatch.setattr(script.subprocess, "run", run)
    monkeypatch.setattr(script.shutil, "which", lambda _: None)
    first = script.compiler_fingerprint()
    assert first == script.compiler_fingerprint()
    version = "two"
    assert first != script.compiler_fingerprint()
    expected = {
        "native": "cc",
        "cross": "aarch64-linux-gnu-gcc",
        "android": "/ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/clang",
    }[target]
    assert calls[0][0] == expected


def test_container_cache_paths_do_not_inherit_host_paths(module, monkeypatch, tmp_path):
    script = module("deploy/docker/entrypoint.py")
    for name in (
        "CCACHE_DIR",
        "CPM_SOURCE_CACHE",
        "MOCCACHE_DIR",
        "CCACHE_BASEDIR",
        "CCACHE_CONFIGPATH",
    ):
        monkeypatch.setenv(name, "/host/only")
    monkeypatch.setenv("CCACHE_MAXSIZE", "3G")
    calls = []
    monkeypatch.setattr(script.shutil, "which", lambda _: "/usr/bin/ccache")
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    script.initialize_caches(tmp_path)
    assert os.environ["CCACHE_DIR"] == str(tmp_path / ".cache/ccache")
    assert os.environ["CPM_SOURCE_CACHE"] == str(tmp_path / ".cache/CPM")
    assert os.environ["MOCCACHE_DIR"] == str(tmp_path / ".cache/moccache")
    assert os.environ["CCACHE_MAXSIZE"] == "3G"
    assert calls[0] == ["ccache", "--zero-stats"]


@pytest.mark.parametrize("start", ["", "1000"])
def test_container_evicts_unused_objects_only_when_ci_sets_the_start(module, monkeypatch, start):
    script = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("QGC_CACHE_USE_START", start)
    monkeypatch.setattr(script.time, "time", lambda: 1300.5)
    monkeypatch.setattr(script.shutil, "which", lambda _: "/usr/bin/ccache")
    monkeypatch.setattr(script, "initialize_caches", lambda source: None)
    monkeypatch.setattr(script, "build", lambda *args: None)
    monkeypatch.setattr(script, "write_performance_report", lambda *args: None)
    calls = []
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    assert script.main(["Release"]) == 0
    assert calls == ([["ccache", "--evict-older-than", "300s"]] if start else [])


def test_failed_build_keeps_failed_phase_time_and_diagnostics(module, monkeypatch, tmp_path):
    script = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("ANDROID_SDK_ROOT", "")
    monkeypatch.setenv("SYSROOT", "")
    ticks = iter([0.0, 1.0, 1.0, 4.0])
    monkeypatch.setattr(script.time, "monotonic", lambda: next(ticks))
    timings = {}
    cache_stats = {}

    def fail(command, **kwargs):
        if "--build" in command:
            raise subprocess.CalledProcessError(7, command)
        return subprocess.CompletedProcess(command, 0, "cache stats\n", "")

    monkeypatch.setattr(script.subprocess, "run", fail)
    with pytest.raises(subprocess.CalledProcessError):
        script.build("Release", timings, cache_stats)
    script.write_performance_report(tmp_path, tmp_path / "build", timings, cache_stats, False)
    report = json.loads((tmp_path / "build/docker-build-report.json").read_text())
    assert report["seconds"] == {"configure": 1.0, "build": 3.0}
    assert report["success"] is False
    assert report["ccache"] == report["moccache"] == "cache stats\n"


def test_docker_forwards_budgets_but_not_host_paths(module, monkeypatch, tmp_path):
    script = module("deploy/docker/run_docker.py")
    monkeypatch.setenv("SOURCE_DIR", str(tmp_path))
    monkeypatch.setenv("CCACHE_MAXSIZE", "2G")
    monkeypatch.setenv("CCACHE_DIR", "/host/cache")
    monkeypatch.setenv("CPM_SOURCE_CACHE", "/host/cpm")
    monkeypatch.setenv("MOCCACHE_MAX_SIZE", "256M")
    monkeypatch.setenv("QGC_CACHE_USE_START", "1000")
    calls = []
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    script.run_image("builder", "Release")
    assert "CCACHE_MAXSIZE=2G" in calls[0]
    assert "MOCCACHE_MAX_SIZE=256M" in calls[0]
    assert "QGC_CACHE_USE_START=1000" in calls[0]
    assert not any("/host/" in arg for arg in calls[0])
    assert f"{tmp_path}:/project/source" in calls[0]


def test_container_configure_reuses_caches_kept_in_the_checkout(module, monkeypatch, tmp_path):
    host = module("deploy/docker/run_docker.py")
    container = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("SOURCE_DIR", str(tmp_path))
    monkeypatch.setenv("QGC_CHECK_RESULT_CACHE_DIR", str(tmp_path / ".cache/ccache/checks"))
    monkeypatch.setenv("QGC_CHECK_RESULT_CACHE_SALT", "cpm=abc")
    monkeypatch.setenv("QGC_LTO_CACHE_DIR", str(tmp_path / ".cache/ccache/lto"))
    monkeypatch.delenv("SYSROOT", raising=False)
    for name in (
        "QT_HOST_PATH",
        "QT_ROOT_DIR_ARM64",
        "ANDROID_SDK_ROOT",
        "ANDROID_NDK_ROOT",
        "ANDROID_PLATFORM",
        "ANDROID_MIN_SDK",
    ):
        monkeypatch.setenv(name, f"/opt/{name}")
    calls = []
    monkeypatch.setattr(
        host.subprocess, "run", lambda command, **kwargs: calls.append(command) or completed()
    )
    monkeypatch.setattr("qgc_tools.configure_inputs.system_header_digest", lambda: "0123abcd")
    host.run_image("builder", "Release")
    run = calls.pop()
    for name in ("QGC_CHECK_RESULT_CACHE_DIR", "QGC_CHECK_RESULT_CACHE_SALT", "QGC_LTO_CACHE_DIR"):
        (value,) = (arg for arg in run if arg.startswith(f"{name}="))
        monkeypatch.setenv(name, value.partition("=")[2])

    container.build("Release")
    assert {
        "-DQGC_CHECK_RESULT_CACHE_DIR:PATH=/project/source/.cache/ccache/checks",
        "-DQGC_CHECK_RESULT_CACHE_SALT:STRING=cpm=abc,system=0123abcd",
        "-DQGC_LTO_CACHE_DIR:PATH=/project/source/.cache/ccache/lto",
    } <= set(calls[0])


@pytest.mark.parametrize("value", [None, "false"])
def test_container_skips_the_appimage_only_when_asked(module, monkeypatch, tmp_path, value):
    host = module("deploy/docker/run_docker.py")
    container = module("deploy/docker/entrypoint.py")
    monkeypatch.setenv("SOURCE_DIR", str(tmp_path))
    for name in ("ANDROID_SDK_ROOT", "SYSROOT", "QGC_CREATE_APPIMAGE"):
        monkeypatch.delenv(name, raising=False)
    if value:
        monkeypatch.setenv("QGC_CREATE_APPIMAGE", value)
    calls = []
    monkeypatch.setattr(
        host.subprocess, "run", lambda command, **kwargs: calls.append(command) or completed()
    )
    host.run_image("builder", "Release")
    assert [arg for arg in calls.pop() if "APPIMAGE" in arg] == (
        [f"QGC_CREATE_APPIMAGE={value}"] if value else []
    )
    container.build("Release")
    assert [arg for arg in calls[0] if "CREATE_APPIMAGE" in arg] == (
        [f"-DQGC_CREATE_APPIMAGE={value}"] if value else []
    )


def test_docker_turns_the_launchers_off_in_the_container_for_a_release_tag(
    module, monkeypatch, tmp_path
):
    script = module("deploy/docker/run_docker.py")
    monkeypatch.setenv("SOURCE_DIR", str(tmp_path))
    calls = []
    monkeypatch.setattr(script.subprocess, "run", lambda command, **kwargs: calls.append(command))
    for name in ("CCACHE_DISABLE", "MOCCACHE_DISABLE"):
        monkeypatch.delenv(name, raising=False)
    script.run_image("builder", "Release")
    # cache_plan.py exports both for a release tag.
    monkeypatch.setenv("CCACHE_DISABLE", "1")
    monkeypatch.setenv("MOCCACHE_DISABLE", "1")
    script.run_image("builder", "Release")
    assert not any("DISABLE" in arg for arg in calls[0])
    assert {"CCACHE_DISABLE=1", "MOCCACHE_DISABLE=1"} <= set(calls[1])


@pytest.mark.parametrize(
    ("timings", "success", "compiled"),
    [
        ({"configure": 1}, False, False),
        ({"configure": 1, "build": 2}, False, False),
        ({"configure": 1, "build": 2}, True, True),
        ({"configure": 1, "build": 2, "install": 1}, False, True),
        ({"configure": 1, "build": 2, "install": 1, "package": 1}, False, True),
    ],
)
def test_docker_report_preserves_compilation_status(
    module, monkeypatch, tmp_path, timings, success, compiled
):
    script = module("deploy/docker/entrypoint.py")
    monkeypatch.setattr(
        script.subprocess,
        "run",
        lambda command, **kwargs: subprocess.CompletedProcess(command, 0, "", ""),
    )
    script.write_performance_report(tmp_path, tmp_path / "build", timings, {}, success)
    report = json.loads((tmp_path / "build/docker-build-report.json").read_text())
    assert report["build_success"] is compiled


@pytest.mark.parametrize("platform,custom", [("mac", False), ("mac", True), ("windows", False)])
def test_deployment_scans_only_application_qml(tmp_path, platform, custom):
    source = tmp_path / "source with spaces"
    source.mkdir()
    (source / "main.cc").touch()
    (source / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\n"
        "project(DeployProbe NONE)\n"
        "set(CMAKE_INSTALL_LIBDIR lib)\n"
        "set(CMAKE_INSTALL_BINDIR bin)\n"
        "add_executable(DeployProbe main.cc)\n"
        f"set(MACOS {'ON' if platform == 'mac' else 'OFF'})\n"
        f"set(WIN32 {'ON' if platform == 'windows' else 'OFF'})\n"
        f"set(QGC_CUSTOM_BUILD {'ON' if custom else 'OFF'})\n"
        'set(QGC_CUSTOM_DIR "custom overlay")\n'
        "function(qt_generate_deploy_qml_app_script)\n"
        '  file(WRITE "${CMAKE_BINARY_DIR}/options.txt" "${ARGV}")\n'
        '  message(FATAL_ERROR "Deployment options captured")\n'
        "endfunction()\n"
        f'include("{REPO_ROOT / "cmake/install/Install.cmake"}")\n'
    )
    result = subprocess.run(
        ["cmake", "-S", str(source), "-B", str(tmp_path / "build")],
        capture_output=True,
        text=True,
    )
    assert "Deployment options captured" in result.stderr
    options = (tmp_path / "build/options.txt").read_text().split(";")
    assert f"-qmldir={source}" not in options
    if platform == "mac":
        assert f"-qmldir={source}/src" in options
        assert (f"-qmldir={source}/custom overlay" in options) is custom
        assert "-no-codesign" in options
    else:
        assert "-no-quick-import" in options
        assert not any(option.startswith("-qmldir=") for option in options)


def _qgc_android(tmp_path: Path, machine: str, *args: str) -> subprocess.CompletedProcess[str]:
    """Run qgc-android with `uname -m` reporting *machine*."""
    uname = tmp_path / "uname"
    uname.write_text(f"#!/bin/sh\necho {machine}\n")
    uname.chmod(0o755)
    return subprocess.run(
        ["bash", str(REPO_ROOT / "deploy/docker/qgc-android.sh"), *args],
        env={**os.environ, "PATH": f"{tmp_path}:{os.environ['PATH']}"},
        capture_output=True,
        text=True,
    )


def test_qgc_android_explains_that_arm64_needs_the_x86_64_image(tmp_path):
    result = _qgc_android(tmp_path, "aarch64", "arm64-v8a", "true")
    assert result.returncode == 1
    assert "--platform linux/amd64" in result.stderr


@pytest.mark.parametrize("args", [("arm64-v8a",), ("mips", "true")])
def test_qgc_android_rejects_missing_commands_and_unknown_abis(tmp_path, args):
    result = _qgc_android(tmp_path, "x86_64", *args)
    assert result.returncode == 2
    assert "arm64-v8a" in result.stderr


@pytest.mark.parametrize(
    ("installed", "docker_daemon", "expected"),
    [
        ({"docker", "podman"}, True, "docker"),
        ({"docker", "podman"}, False, "podman"),
        ({"docker"}, False, None),
        (set(), False, None),
    ],
)
def test_container_engine_must_answer(module, monkeypatch, installed, docker_daemon, expected):
    script = module("deploy/docker/run_docker.py")
    monkeypatch.setattr(script.shutil, "which", lambda name: name if name in installed else None)
    monkeypatch.setattr(
        script.subprocess,
        "run",
        lambda command, **kwargs: subprocess.CompletedProcess(
            command, int(command[0] == "docker" and not docker_daemon)
        ),
    )
    if expected is None:
        with pytest.raises(FileNotFoundError, match="nor Podman"):
            script.container_engine()
    else:
        assert script.container_engine() == expected


@pytest.mark.parametrize("engine", ["docker", "podman"])
@pytest.mark.parametrize("worktree", [False, True])
def test_just_in_a_container_keeps_its_build_apart(
    module, monkeypatch, tmp_path, engine: str, worktree: bool
):
    script = module("deploy/docker/run_docker.py")
    root = tmp_path / "checkout"
    git = tmp_path / "main/.git" if worktree else root / ".git"
    monkeypatch.setattr(script, "REPO_ROOT", root)
    monkeypatch.setattr(script, "container_engine", lambda: engine)
    monkeypatch.setenv("LABELS", "Unit")
    monkeypatch.setenv("CMAKE_PREFIX_PATH", "/host/prefix")
    calls = []

    def run(command, **kwargs):
        calls.append(command)
        return subprocess.CompletedProcess(command, 3, stdout=f"{git}\n")

    monkeypatch.setattr(script.subprocess, "run", run)
    assert script.main(["just", "test", "--flag", "a b"]) == 3

    command = calls[-1]
    volumes = {command[i + 1] for i, arg in enumerate(command) if arg == "--volume"}
    state = root / ".cache/container"
    assert {
        f"{root}:{root}",
        f"{state}/build:{root}/build",
        f"{state}/tools/.venv:{root}/tools/.venv",
    } <= volumes
    assert all(Path(volume.split(":")[0]).is_dir() for volume in volumes)
    assert (f"{git}:{git}" in volumes) is worktree
    assert "LABELS=Unit" in command
    assert not any("/host/" in arg for arg in command)
    assert ("--userns=keep-id" in command) is (engine == "podman")
    assert command[-4:] == ["just", "test", "--flag", "a b"]
