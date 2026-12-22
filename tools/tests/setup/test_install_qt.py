"""Tests for tools/setup/install_qt.py."""

from __future__ import annotations

import hashlib
import json
import shutil
import subprocess
import sys
from dataclasses import replace
from typing import TYPE_CHECKING

import pytest
from qgc_tools.cmake_configure import find_qt_cmake
from setup import install_qt
from setup.install_qt import (
    QtPlan,
    _run_aqt_with_retries,
    compute_cache_digest,
    plan_install,
    resolve_arch_dir,
    resolve_preinstalled_qt,
    resolve_qt_root,
)
from setup.qt_installer.repo import QtRequest

from .._helpers import TOOLS_DIR, read_github_file, write_files

if TYPE_CHECKING:
    from pathlib import Path

pytestmark = pytest.mark.windows


@pytest.fixture(autouse=True)
def _no_installer_override(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.delenv("QGC_QT_INSTALLER", raising=False)


@pytest.fixture
def qgc_installs(monkeypatch: pytest.MonkeyPatch) -> list[tuple[str, QtRequest]]:
    """Record QGC installer calls instead of downloading; each creates the arch directory."""
    calls: list[tuple[str, QtRequest]] = []

    def fake_install(request: QtRequest, outdir: Path) -> Path:
        calls.append(("install", request))
        root = outdir / request.version / resolve_arch_dir(request.arch)
        root.mkdir(parents=True, exist_ok=True)
        return root

    monkeypatch.setattr(install_qt, "install", fake_install)
    monkeypatch.setattr(
        install_qt,
        "ensure_host_desktop",
        lambda request, _outdir: calls.append(("desktop", request)),
    )
    return calls


def test_configured_container_install_reuses_qt_policy(monkeypatch, tmp_path):
    config = tmp_path / "build-config.json"
    config.write_text(json.dumps({"qt": {"version": "6.8.3", "modules": "qtcharts qtlocation"}}))
    monkeypatch.setenv("CONFIG_FILE", str(config))
    monkeypatch.setattr(install_qt, "tool_command", lambda *args, **kwargs: ["locked-aqt"])
    commands = []
    monkeypatch.setattr(install_qt, "_run_aqt_with_retries", commands.append)
    root = tmp_path / "Qt/6.8.3/android_arm64_v8a"
    root.mkdir(parents=True)
    assert (
        install_qt.main(
            [
                "install",
                "--from-config",
                "--host",
                "all_os",
                "--target",
                "android",
                "--arch",
                "android_arm64_v8a",
                "--outdir",
                str(tmp_path / "Qt"),
                "--autodesktop",
                "--installer",
                "aqt",
            ]
        )
        == 0
    )
    assert commands == [
        [
            "locked-aqt",
            "install-qt",
            "all_os",
            "android",
            "6.8.3",
            "android_arm64_v8a",
            "--outputdir",
            str(tmp_path / "Qt"),
            "--modules",
            "qtcharts",
            "qtlocation",
            "--autodesktop",
        ]
    ]


def test_qgc_installer_installs_the_desktop_host_qt_first(tmp_path, qgc_installs) -> None:
    argv = ["install", "--version", "6.12.0", "--host", "all_os", "--target", "android"]
    argv += ["--arch", "android_armv7", "--modules", "qtlocation", "--archives", ""]
    assert (
        install_qt.main([*argv, "--outdir", str(tmp_path), "--autodesktop", "--installer", "qgc"])
        == 0
    )

    request = QtRequest("all_os", "android", "6.12.0", "android_armv7", ("qtlocation",))
    assert qgc_installs == [("desktop", request), ("install", request)]


class TestLocal:
    """`local` (`just qt`) installs the configured Qt into ~/Qt unless configure already finds it."""

    @pytest.fixture(autouse=True)
    def _linux_host_with_empty_home(self, monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
        config = tmp_path / "build-config.json"
        config.write_text(
            json.dumps({"qt": {"version": "6.8.3", "modules": "qtcharts qtlocation"}})
        )
        monkeypatch.setenv("CONFIG_FILE", str(config))
        monkeypatch.delenv("QT_ROOT_DIR", raising=False)
        monkeypatch.setattr("common.qt.Path.home", lambda: tmp_path / "home")
        for check in ("is_windows", "is_macos", "is_linux"):
            monkeypatch.setattr(f"common.qt.{check}", lambda: False)
        monkeypatch.setattr("common.qt.host_arch", lambda: "x86_64")
        monkeypatch.setattr(install_qt, "local_desktop_qt", lambda: ("linux", "linux_gcc_64"))

    @pytest.fixture
    def installs(self, monkeypatch: pytest.MonkeyPatch) -> list[tuple[object, ...]]:
        """Record install_qt() calls instead of downloading; each creates the kit's qt-cmake."""
        calls: list[tuple[object, ...]] = []

        def fake_install_qt(host, target, version, arch, outdir, modules, **_kwargs) -> Path:
            calls.append((host, target, version, arch, outdir, modules))
            return self._kit(outdir / version / resolve_arch_dir(arch))

        monkeypatch.setattr(install_qt, "install_qt", fake_install_qt)
        return calls

    @staticmethod
    def _kit(root: Path) -> Path:
        qt_cmake = root / "bin" / "qt-cmake"
        qt_cmake.parent.mkdir(parents=True)
        qt_cmake.touch(mode=0o755)
        return root

    def test_installs_the_configured_qt_where_configure_finds_it(
        self, tmp_path: Path, installs, capsys
    ) -> None:
        assert install_qt.main(["local"]) == 0

        outdir = tmp_path / "home" / "Qt"
        assert installs == [
            ("linux", "desktop", "6.8.3", "linux_gcc_64", outdir, "qtcharts qtlocation")
        ]
        assert find_qt_cmake() == outdir / "6.8.3" / "gcc_64" / "bin" / "qt-cmake"
        assert capsys.readouterr().out.splitlines() == [
            f"Installing Qt 6.8.3 (linux_gcc_64) into {outdir}",
            f"Qt installed at {outdir / '6.8.3' / 'gcc_64'}",
        ]

    def test_installed_version_is_a_no_op(self, tmp_path: Path, installs, capsys) -> None:
        root = self._kit(tmp_path / "home" / "Qt" / "6.8.3" / "gcc_64")

        assert install_qt.main(["local"]) == 0
        assert installs == []
        assert (
            capsys.readouterr().out == f"Qt 6.8.3 is already installed at {root}; nothing to do.\n"
        )

    def test_dry_run_reports_without_installing(self, tmp_path: Path, installs, capsys) -> None:
        assert install_qt.main(["local", "--dry-run"]) == 0
        assert installs == []
        assert capsys.readouterr().out == (
            f"Would install Qt 6.8.3 (linux_gcc_64) into {tmp_path / 'home' / 'Qt'}\n"
        )

    @pytest.mark.parametrize("selector", ["--qt-root (QT_DIR)", "QT_ROOT_DIR"])
    def test_another_qt_selected_for_configure_is_left_alone(
        self, monkeypatch: pytest.MonkeyPatch, tmp_path: Path, installs, capsys, selector: str
    ) -> None:
        root = self._kit(tmp_path / "custom" / "6.7.0" / "gcc_64")
        argv = ["local"]
        if selector == "QT_ROOT_DIR":
            monkeypatch.setenv("QT_ROOT_DIR", str(root))
        else:
            argv += ["--qt-root", str(root)]

        assert install_qt.main(argv) == 0
        assert installs == []
        assert capsys.readouterr().out.startswith(f"Not installing Qt 6.8.3: {selector} selects")

    def test_names_the_kit_configure_selects_instead(
        self, tmp_path: Path, installs, capsys
    ) -> None:
        home_qt = tmp_path / "home" / "Qt"
        newer = self._kit(home_qt / "6.9.0" / "gcc_64")

        assert install_qt.main(["local"]) == 0
        assert capsys.readouterr().out.splitlines()[-1] == (
            f"Configure selects the Qt at {newer} instead; "
            f"set QT_ROOT_DIR={home_qt / '6.8.3' / 'gcc_64'} to build with Qt 6.8.3."
        )


@pytest.mark.parametrize(
    ("os_host", "machine", "host", "arch", "kit_dir"),
    [
        ("linux", "x86_64", "linux", "linux_gcc_64", "gcc_64"),
        ("linux", "aarch64", "linux_arm64", "linux_gcc_arm64", "gcc_arm64"),
        ("mac", "aarch64", "mac", "clang_64", "macos"),
        ("windows", "x86_64", "windows", "win64_msvc2022_64", "msvc2022_64"),
        ("windows", "aarch64", "windows_arm64", "win64_msvc2022_arm64", "msvc2022_arm64"),
    ],
)
def test_local_desktop_qt_is_the_kit_ci_installs_and_configure_searches(
    monkeypatch: pytest.MonkeyPatch, os_host, machine, host, arch, kit_dir
) -> None:
    monkeypatch.setattr(install_qt, "effective_host", lambda _host: os_host)
    monkeypatch.setattr(install_qt, "host_arch", lambda: machine)

    assert install_qt.local_desktop_qt() == (host, arch)
    assert resolve_arch_dir(arch) == kit_dir


class TestInstallerSelection:
    def test_unknown_environment_value_fails(self, monkeypatch, tmp_path, capsys) -> None:
        monkeypatch.setenv("QGC_QT_INSTALLER", "7z")
        argv = ["plan", "--outdir", str(tmp_path), "--version", "6.12.0", "--arch", "linux_gcc_64"]
        assert install_qt.main(argv) == 1
        assert "Unknown Qt installer '7z'" in capsys.readouterr().out


class TestComputeCacheDigest:
    def test_installer_separates_caches(self) -> None:
        assert compute_cache_digest("qtgraphs", "", "aqt") == compute_cache_digest("qtgraphs", "")
        expected = hashlib.sha256(b"qtgraphs\n\ninstaller=qgc").hexdigest()
        assert compute_cache_digest("qtgraphs", "", "qgc") == expected


class TestResolveQtRoot:
    def test_missing_path_exits(self, tmp_path: Path) -> None:
        with pytest.raises(SystemExit):
            resolve_qt_root(tmp_path, "6.8.3", "gcc_64")


class TestResolvePreinstalledQt:
    @staticmethod
    def _create_sdk(tmp_path: Path, modules: str = "qtgraphs qtlocation") -> Path:
        qt_root = tmp_path / "Qt" / "6.8.3" / "gcc_64"
        (qt_root / "bin").mkdir(parents=True)
        (qt_root / ".qgc-modules").write_text(modules, encoding="utf-8")
        return qt_root

    def test_missing_requested_module_is_rejected(self, tmp_path: Path) -> None:
        self._create_sdk(tmp_path, "qtgraphs")

        assert resolve_preinstalled_qt(tmp_path, "6.8.3", "gcc_64", "qtlocation") is None

    def test_archive_subset_is_rejected(self, tmp_path: Path) -> None:
        self._create_sdk(tmp_path)

        assert resolve_preinstalled_qt(tmp_path, "6.8.3", "gcc_64", archives="qtbase") is None

    def test_unmanaged_sdk_is_rejected(self, tmp_path: Path) -> None:
        qt_root = tmp_path / "Qt" / "6.8.3" / "gcc_64"
        (qt_root / "bin").mkdir(parents=True)

        assert resolve_preinstalled_qt(tmp_path, "6.8.3", "gcc_64") is None


class TestPlan:
    def test_outputs_unchanged_cache_inputs(self, monkeypatch, tmp_path, gh_output) -> None:
        monkeypatch.setenv("GITHUB_WORKSPACE", str(tmp_path))
        args = ["--version", "6.8.3", "--host", "windows", "--arch", "win64_msvc2022_64"]
        outdir = tmp_path / ".qt" / "Qt"
        assert (
            install_qt.main(
                [
                    "plan",
                    "--outdir",
                    str(outdir),
                    *args,
                    "--modules",
                    "qtgraphs",
                    "--installer",
                    "aqt",
                ]
            )
            == 0
        )

        # aqt keeps the former `${cache_dir}/Qt/${version}/${arch_dir}` path and digest exactly.
        plan = QtPlan("windows", "desktop", "6.8.3", "win64_msvc2022_64", str(outdir), "qtgraphs")
        digest = hashlib.sha256(b"qtgraphs\n").hexdigest()
        assert gh_output.read_text().splitlines() == [
            "version=6.8.3",
            "installer=aqt",
            f"key=qt-windows-desktop-win64_msvc2022_64-6.8.3-{digest}",
            "cache_path=.qt/Qt/6.8.3/msvc2022_64",
            "preinstalled_root=",
            "save=false",
            f"plan={plan.to_json()}",
        ]

    def test_version_defaults_to_build_config(self, monkeypatch, tmp_path, gh_output) -> None:
        config = tmp_path / "build-config.json"
        config.write_text(json.dumps({"qt": {"version": "6.9.1", "modules": "qtgraphs"}}))
        monkeypatch.setenv("CONFIG_FILE", str(config))
        monkeypatch.setenv("GITHUB_WORKSPACE", str(tmp_path))
        outdir = tmp_path / ".qt" / "Qt"

        assert install_qt.main(["plan", "--outdir", str(outdir), "--arch", "linux_gcc_64"]) == 0

        outputs = gh_output.read_text().splitlines()
        assert outputs[0] == "version=6.9.1"
        assert "cache_path=.qt/Qt/6.9.1/gcc_64" in outputs
        # An empty --version also selects the configured version.
        gh_output.write_text("")
        argv = ["plan", "--outdir", str(outdir), "--arch", "linux_gcc_64", "--version", ""]
        assert install_qt.main(argv) == 0
        assert gh_output.read_text().splitlines()[0] == "version=6.9.1"

    def test_reports_compatible_preinstalled_sdk_and_saves_only_fresh_installs(
        self, tmp_path
    ) -> None:
        prefix = tmp_path / "sdk"
        qt_root = TestResolvePreinstalledQt._create_sdk(prefix)
        request = QtPlan("linux", "desktop", "6.8.3", "linux_gcc_64", str(tmp_path / ".qt/Qt"))

        plan = plan_install(replace(request, modules="qtlocation"), str(prefix), save_allowed=True)

        assert plan["preinstalled_root"] == str(qt_root)
        assert (plan["key"], plan["save"]) == ("", "false")
        assert QtPlan.from_json(plan["plan"]).preinstalled_root == str(qt_root)
        fresh = plan_install(request, save_allowed=True)
        assert (fresh["preinstalled_root"], fresh["save"]) == ("", "true")
        assert fresh["key"]
        assert plan_install(request)["save"] == "false"

    @pytest.mark.parametrize("arch", ["ios_device", "ios_simulator_x86_64"])
    def test_ios_kits_are_installed_without_a_cache(self, tmp_path, arch) -> None:
        request = QtPlan("mac", "ios", "6.12.0", arch, str(tmp_path / ".qt/Qt"))
        plan = plan_install(request, save_allowed=True)
        assert (plan["key"], plan["save"]) == ("", "false")


class TestEnsure:
    @staticmethod
    def _plan(tmp_path: Path, **changes: str) -> QtPlan:
        plan = QtPlan("linux", "desktop", "6.8.3", "linux_gcc_64", str(tmp_path / "Qt"))
        return replace(plan, **changes)

    @staticmethod
    def _ensure(plan: QtPlan, *extra: str) -> int:
        return install_qt.main(["ensure", "--plan", plan.to_json(), *extra])

    @pytest.fixture
    def aqt_calls(self, monkeypatch: pytest.MonkeyPatch) -> list[list[str]]:
        calls: list[list[str]] = []
        monkeypatch.setattr(install_qt, "tool_command", lambda *args, **kwargs: ["aqt"])
        monkeypatch.setattr(install_qt, "_run_aqt_with_retries", calls.append)
        return calls

    def test_preinstalled_sdk_is_exported_without_install(
        self, tmp_path, aqt_calls, gh_output, gh_env, gh_path
    ) -> None:
        qt_root = tmp_path / "sdk/Qt/6.8.3/gcc_64"
        plan = self._plan(tmp_path, preinstalled_root=str(qt_root))

        assert self._ensure(plan, "--cache-hit", "") == 0

        assert aqt_calls == []
        assert gh_output.read_text() == f"qt_root_dir={qt_root}\nsource=preinstalled\n"
        assert gh_env.read_text() == f"QT_ROOT_DIR={qt_root}\n"
        assert gh_path.read_text() == f"{qt_root / 'bin'}\n"

    def test_cache_hit_reuses_restored_tree(self, tmp_path, aqt_calls, gh_output) -> None:
        qt_root = tmp_path / "Qt/6.8.3/gcc_64"
        qt_root.mkdir(parents=True)

        assert self._ensure(self._plan(tmp_path), "--cache-hit", "true") == 0

        assert aqt_calls == []
        assert gh_output.read_text() == f"qt_root_dir={qt_root}\nsource=cache\n"

    def test_cache_miss_uses_the_planned_request(
        self, monkeypatch, tmp_path, gh_output, qgc_installs
    ) -> None:
        # The installer override applies once, when planning: the cache digest covers it.
        monkeypatch.setenv("QGC_QT_INSTALLER", "qgc")
        argv = ["plan", "--outdir", str(tmp_path / "Qt"), "--version", "6.8.3", "--host", "mac"]
        argv += ["--target", "ios", "--arch", "ios_device", "--modules", "qtgraphs"]
        argv += ["--archives", "qtbase"]
        assert install_qt.main(argv) == 0
        plan = read_github_file(gh_output)["plan"]
        monkeypatch.setenv("QGC_QT_INSTALLER", "aqt")
        gh_output.write_text("")

        assert install_qt.main(["ensure", "--plan", plan, "--export-env", "false"]) == 0

        request = QtRequest("mac", "ios", "6.8.3", "ios_device", ("qtgraphs",), ("qtbase",))
        assert qgc_installs == [("install", request)]
        assert read_github_file(gh_output) == {
            "qt_root_dir": str(tmp_path / "Qt/6.8.3/ios_device"),
            "source": "installed",
        }


class TestCompare:
    def test_reports_parity_in_the_job_summary(self, tmp_path, gh_summary, capsys) -> None:
        for name in ("aqt", "qgc"):
            write_files(tmp_path / name / "6.12.0/msvc2022_arm64", {"bin/qmake.exe": "x"})
        argv = ["compare", "--version", "6.12.0", "--arch", "win64_msvc2022_arm64_cross_compiled"]
        argv += ["--reference", str(tmp_path / "aqt"), "--candidate", str(tmp_path / "qgc")]

        assert install_qt.main(argv) == 0
        summary = gh_summary.read_text()
        assert summary.startswith(
            "### Qt installer parity: Qt 6.12.0 win64_msvc2022_arm64_cross_compiled\n"
        )
        assert "| Result | identical apart from known differences |" in summary
        assert summary in capsys.readouterr().out

        write_files(tmp_path / "qgc/6.12.0/msvc2022_arm64", {"bin/qmake.exe": "y"})
        assert install_qt.main(argv) == 1


def test_docker_image_ships_the_qt_installer(tmp_path) -> None:
    dockerfile = (TOOLS_DIR.parent / "deploy/docker/Dockerfile").read_text(encoding="utf-8")
    assert "COPY tools/setup/qt_installer/ /tmp/tools/setup/qt_installer/\n" in dockerfile
    tools = tmp_path / "tools"
    for package in ("common", "qgc_tools", "setup/qt_installer"):
        shutil.copytree(TOOLS_DIR / package, tools / package)
    shutil.copy2(TOOLS_DIR / "_bootstrap.py", tools)
    shutil.copy2(TOOLS_DIR / "setup/install_qt.py", tools / "setup")

    result = subprocess.run(
        [sys.executable, "-I", "-S", str(tools / "setup/install_qt.py"), "--help"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode == 0, result.stderr


class TestRunAqtWithRetries:
    @staticmethod
    def _fake_run(returncodes: list[int], calls: list[list[str]]):
        seq = iter(returncodes)

        def _run(args: list[str], check: bool = False, **_kwargs) -> subprocess.CompletedProcess:
            calls.append(args)
            code = next(seq)
            if check and code:
                raise subprocess.CalledProcessError(code, args)
            return subprocess.CompletedProcess(args, code)

        return _run

    def test_raises_after_exhausting_attempts(self, monkeypatch: pytest.MonkeyPatch) -> None:
        calls: list[list[str]] = []
        monkeypatch.setattr("common.proc.subprocess.run", self._fake_run([254] * 3, calls))
        monkeypatch.setattr("common.proc.time.sleep", lambda _s: None)
        with pytest.raises(subprocess.CalledProcessError):
            _run_aqt_with_retries(["aqt", "install-qt"])
        assert len(calls) == install_qt._AQT_MAX_ATTEMPTS
