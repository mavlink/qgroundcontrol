"""Tests for ccache_helper.py."""

from __future__ import annotations

import json
import os
import re
import stat
import subprocess
import sys
import tarfile
import time
import zipfile
from pathlib import Path
from unittest.mock import patch

import pytest
from ci.cache import ccache_helper
from ci.cache.ccache_helper import (
    ccache_misses,
    main,
    moccache_misses,
    parse_min_misses,
    pinned_release,
    should_save_cache,
)
from common.build_config import load_build_config

from ..._helpers import read_github_file

pytestmark = pytest.mark.windows

PINS = load_build_config()["tools"]
CCACHE_VERSION, CCACHE_SHA256 = PINS["ccache"]["version"], PINS["ccache"]["sha256"]
MOLD_VERSION, MOLD_SHA256 = PINS["mold"]["version"], PINS["mold"]["sha256"]
SCCACHE_VERSION, SCCACHE_SHA256 = PINS["sccache"]["version"], PINS["sccache"]["sha256"]
CCACHE_URL = f"https://github.com/ccache/ccache/releases/download/v{CCACHE_VERSION}"
MOLD_URL = f"https://github.com/rui314/mold/releases/download/v{MOLD_VERSION}"
SCCACHE_URL = f"https://github.com/mozilla/sccache/releases/download/v{SCCACHE_VERSION}"


@pytest.mark.parametrize(
    ("digests", "platforms"),
    [
        (
            CCACHE_SHA256,
            {
                "linux-x86_64-glibc",
                "linux-aarch64-glibc",
                "windows-x86_64",
                "windows-aarch64",
                "darwin",
            },
        ),
        (MOLD_SHA256, {"x86_64", "aarch64"}),
        (SCCACHE_SHA256, {"x86_64", "aarch64"}),
    ],
)
def test_pinned_digests_cover_every_runner_platform(digests, platforms):
    # A malformed or missing digest would otherwise surface as a checksum mismatch mid-install.
    assert set(digests) == platforms
    for platform, digest in digests.items():
        assert re.fullmatch(r"[0-9a-f]{64}", digest), platform


def test_pinned_release_reads_the_build_config_tools_section(tmp_path, monkeypatch):
    config = tmp_path / "build-config.json"
    pin = {"repository": "rui314/mold", "version": "9.8.7", "sha256": {"x86_64": "a" * 64}}
    config.write_text(json.dumps({"tools": {"mold": pin}}), encoding="utf-8")
    monkeypatch.setenv("CONFIG_FILE", str(config))
    assert pinned_release("mold") == (
        "9.8.7",
        {"x86_64": "a" * 64},
        "https://github.com/rui314/mold/releases/download/v9.8.7",
    )


class TestCLI:
    """Tests for subcommand dispatch."""

    def test_no_subcommand_returns_error(self):
        assert main([]) == 1


class TestInstall:
    """Tests for the per-OS compiler-tool install dispatch."""

    @pytest.fixture
    def runner(self, monkeypatch, gh_path, gh_env):
        monkeypatch.setenv("RUNNER_ARCH", "ARM64")
        installed = []

        def fake_install(url, sha256, member, dest, *, sudo=False):
            installed.append((url, sha256, member, dest, sudo))
            return dest

        monkeypatch.setattr("ci.cache.ccache_helper._install_pinned", fake_install)
        return installed

    @staticmethod
    def _platform(monkeypatch, name):
        for check in ("linux", "macos", "windows"):
            monkeypatch.setattr(
                f"ci.cache.ccache_helper.is_{check}", lambda check=check: check == name
            )

    @pytest.fixture
    def linux(self, runner, monkeypatch, tmp_path):
        self._platform(monkeypatch, "linux")
        commands = []
        monkeypatch.setattr(
            "ci.cache.ccache_helper._run", lambda command: commands.append(command) or ""
        )
        return commands

    def test_linux_installs_pinned_ccache_and_mold_for_the_runner_arch(
        self, runner, linux, monkeypatch, gh_path, gh_env
    ):
        monkeypatch.setattr("ci.cache.ccache_helper._on_path", lambda tool, version: False)
        assert main(["install"]) == 0
        ccache = f"ccache-{CCACHE_VERSION}-linux-aarch64-glibc"
        mold = f"mold-{MOLD_VERSION}-aarch64-linux"
        assert runner == [
            (
                f"{CCACHE_URL}/{ccache}.tar.xz",
                CCACHE_SHA256["linux-aarch64-glibc"],
                f"{ccache}/ccache",
                Path("/usr/local/bin/ccache"),
                True,
            ),
            (
                f"{MOLD_URL}/{mold}.tar.gz",
                MOLD_SHA256["aarch64"],
                f"{mold}/bin/mold",
                Path("/usr/local/bin/mold"),
                True,
            ),
        ]
        assert linux == [["sudo", "ln", "-sf", "mold", str(Path("/usr/local/bin/ld.mold"))]]
        assert gh_path.read_text() == gh_env.read_text() == ""

    @pytest.mark.parametrize(("current", "installed"), [("ccache", "mold"), ("mold", "ccache")])
    def test_linux_skips_a_tool_whose_pinned_version_is_on_path(
        self, runner, linux, monkeypatch, current, installed
    ):
        versions = []

        def on_path(tool, version):
            versions.append((tool, version))
            return tool == current

        monkeypatch.setattr("ci.cache.ccache_helper._on_path", on_path)
        assert main(["install"]) == 0
        assert versions == [("ccache", CCACHE_VERSION), ("mold", MOLD_VERSION)]
        assert [dest.name for _, _, _, dest, _ in runner] == [installed]
        assert bool(linux) == (installed == "mold")

    def test_linux_selects_a_pinned_sccache_already_on_path(
        self, runner, linux, monkeypatch, gh_env
    ):
        monkeypatch.setattr("ci.cache.ccache_helper._on_path", lambda tool, version: True)
        monkeypatch.setattr("ci.cache.ccache_helper.shutil.which", lambda tool: f"/opt/{tool}")
        assert main(["install", "--compiler-cache", "sccache"]) == 0
        assert runner == []
        assert gh_env.read_text() == f"QGC_CACHE_PROGRAM={Path('/opt/sccache')}\n"

    @pytest.mark.parametrize("platform", ["macos", "windows"])
    def test_sccache_pilot_is_linux_only(self, runner, monkeypatch, tmp_path, platform):
        self._platform(monkeypatch, platform)
        with pytest.raises(RuntimeError, match="sccache pilot"):
            main(["install", "--compiler-cache", "sccache", "--runner-temp", str(tmp_path)])
        assert runner == []

    @pytest.mark.parametrize(
        ("probed", "pinned", "on_path"),
        [((2, 41), "2.41.0", True), ((4, 13, 6), "4.13.6", True), ((4, 12, 1), "4.13.6", False)],
    )
    def test_on_path_compares_the_pinned_version(self, probed, pinned, on_path, capsys):
        with patch("ci.cache.ccache_helper.probe_version", return_value=probed):
            assert ccache_helper._on_path("tool", pinned) is on_path
        assert ("already installed" in capsys.readouterr().out) is on_path

    def test_macos_installs_under_runner_temp_and_selects_the_binary(
        self, runner, monkeypatch, tmp_path, gh_path, gh_env
    ):
        self._platform(monkeypatch, "macos")
        assert main(["install", "--runner-temp", str(tmp_path)]) == 0
        binary = tmp_path / "ccache" / "bin" / "ccache"
        stem = f"ccache-{CCACHE_VERSION}-darwin"
        assert runner == [
            (
                f"{CCACHE_URL}/{stem}.tar.gz",
                CCACHE_SHA256["darwin"],
                f"{stem}/ccache",
                binary,
                False,
            )
        ]
        assert gh_path.read_text() == f"{binary.parent}\n"
        assert gh_env.read_text() == f"QGC_CACHE_PROGRAM={binary}\n"

    def test_windows_installs_the_runner_arch_binary_on_path(
        self, runner, monkeypatch, tmp_path, gh_path, gh_env
    ):
        self._platform(monkeypatch, "windows")
        monkeypatch.setenv("RUNNER_TEMP", str(tmp_path))
        assert main(["install"]) == 0
        stem = f"ccache-{CCACHE_VERSION}-windows-aarch64"
        install_dir = tmp_path / stem
        assert runner == [
            (
                f"{CCACHE_URL}/{stem}.zip",
                CCACHE_SHA256["windows-aarch64"],
                f"{stem}/ccache.exe",
                install_dir / "ccache.exe",
                False,
            )
        ]
        assert gh_path.read_text() == f"{install_dir}\n"
        assert gh_env.read_text() == ""

    @pytest.mark.parametrize("platform", ["macos", "windows"])
    def test_runner_temp_is_required_off_linux(self, runner, monkeypatch, platform):
        self._platform(monkeypatch, platform)
        with pytest.raises(RuntimeError, match="RUNNER_TEMP"):
            main(["install"])
        assert runner == []


class TestInstallPinned:
    """The shared installer verifies, extracts, installs and runs one release binary."""

    @pytest.fixture
    def release(self, tmp_path, monkeypatch):
        assets = tmp_path / "assets"
        assets.mkdir()
        downloads = []
        commands = []

        def download(url, dest, *, expected_sha256):
            downloads.append((url, expected_sha256))
            dest.write_bytes((assets / url.rsplit("/", 1)[-1]).read_bytes())

        def run(command):
            commands.append(command)
            return subprocess.CompletedProcess(command, 0, "tool version 1.2.3\n", "")

        monkeypatch.setattr("common.net.download_file", download)
        monkeypatch.setattr("ci.cache.ccache_helper.run_captured", run)
        return assets, downloads, commands

    @staticmethod
    def _tar(path: Path, member: str) -> None:
        source = path.parent / "payload"
        source.write_text("binary")
        with tarfile.open(path, "w:xz") as tar:
            tar.add(source, arcname=member)

    def test_zip_member_is_copied_executable_and_checked(self, release, tmp_path, capsys):
        assets, downloads, commands = release
        with zipfile.ZipFile(assets / "tool-1.2.3.zip", "w") as archive:
            archive.writestr("tool-1.2.3/tool.exe", "binary")
        dest = tmp_path / "install" / "tool.exe"

        result = ccache_helper._install_pinned(
            "https://example.test/v1.2.3/tool-1.2.3.zip", "a" * 64, "tool-1.2.3/tool.exe", dest
        )

        assert result == dest
        assert dest.read_text() == "binary"
        if sys.platform != "win32":
            assert stat.S_IMODE(dest.stat().st_mode) == 0o755
        assert downloads == [("https://example.test/v1.2.3/tool-1.2.3.zip", "a" * 64)]
        assert commands == [[str(dest), "--version"]]
        assert "tool version 1.2.3" in capsys.readouterr().out

    def test_sudo_installs_tar_member_into_the_system_prefix(self, release):
        assets, _, commands = release
        self._tar(assets / "tool-linux.tar.xz", "tool-linux/bin/tool")
        dest = Path("/usr/local/bin/tool")

        ccache_helper._install_pinned(
            "https://example.test/tool-linux.tar.xz",
            "b" * 64,
            "tool-linux/bin/tool",
            dest,
            sudo=True,
        )

        install, version = commands
        assert install[:5] == ["sudo", "install", "-D", "-m", "0755"]
        assert Path(install[5]).as_posix().endswith("tool-linux/bin/tool")
        assert install[6] == str(dest)
        assert version == [str(dest), "--version"]

    def test_sccache_pin_installs_from_the_release_archive_layout(self, release, monkeypatch):
        assets, downloads, commands = release
        stem = f"sccache-v{SCCACHE_VERSION}-x86_64-unknown-linux-musl"
        source = assets / "payload"
        source.write_text("binary")
        with tarfile.open(assets / f"{stem}.tar.gz", "w:gz") as tar:
            tar.add(source, arcname=f"{stem}/sccache")
            tar.add(source, arcname=f"{stem}/README.md")
        monkeypatch.setenv("RUNNER_ARCH", "X64")
        monkeypatch.setattr("ci.cache.ccache_helper.is_linux", lambda: True)
        monkeypatch.setattr(
            "ci.cache.ccache_helper._on_path", lambda tool, version: tool != "sccache"
        )

        ccache_helper.install_compiler_tools(None, "sccache")

        assert downloads == [(f"{SCCACHE_URL}/{stem}.tar.gz", SCCACHE_SHA256["x86_64"])]
        install, version = commands
        assert Path(install[5]).as_posix().endswith(f"{stem}/sccache")
        assert install[6] == version[0] == str(Path("/usr/local/bin/sccache"))

    def test_symlinked_member_is_rejected(self, release, tmp_path):
        assets, _, commands = release
        with tarfile.open(assets / "tool.tar.gz", "w:gz") as tar:
            link = tarfile.TarInfo("tool/tool")
            link.type = tarfile.SYMTYPE
            link.linkname = "other"
            tar.addfile(link)
        with pytest.raises(RuntimeError, match="No regular file tool/tool"):
            ccache_helper._install_pinned(
                "https://example.test/tool.tar.gz", "e" * 64, "tool/tool", tmp_path / "tool"
            )
        assert commands == []

    def test_failing_install_command_reports_stderr(self, release, tmp_path, monkeypatch):
        assets, _, _ = release
        self._tar(assets / "tool.tar.xz", "tool/tool")
        monkeypatch.setattr(
            "ci.cache.ccache_helper.run_captured",
            lambda command: subprocess.CompletedProcess(command, 1, "", "permission denied"),
        )
        with pytest.raises(RuntimeError, match="permission denied"):
            ccache_helper._install_pinned(
                "https://example.test/tool.tar.xz", "d" * 64, "tool/tool", tmp_path / "t", sudo=True
            )


_DOCKER_SHOW_STATS = """Cacheable calls:   1932 / 1932 (100.0%)
  Hits:            1926 / 1932 (99.69%)
    Direct:        1926 / 1926 (100.0%)
    Preprocessed:     0 / 1926 ( 0.00%)
  Misses:             6 / 1932 ( 0.31%)
Local storage:
  Cache size (GB):  4.9 /  5.0 (98.80%)
  Hits:            1926 / 1932 (99.69%)
  Misses:             6 / 1932 ( 0.31%)
"""


class TestSaveGate:
    """Pull requests skip compiler/moc cache saves that would add few entries."""

    @pytest.mark.parametrize(
        ("event", "misses", "minimum", "save"),
        [
            ("pull_request", 5, 20, False),
            ("pull_request", 0, 20, False),
            ("pull_request", 19, 20, False),
            ("pull_request", 20, 20, True),
            ("pull_request", 1500, 20, True),
            ("pull_request", None, 20, True),
            ("pull_request", 5, 0, True),
            ("pull_request", 5, -1, True),
            ("push", 0, 20, True),
            ("schedule", 0, 20, True),
            ("workflow_dispatch", 0, 20, True),
            ("merge_group", 0, 20, True),
            ("pull_request_target", 0, 20, True),
        ],
    )
    def test_should_save_cache(self, event, misses, minimum, save):
        assert should_save_cache(event, misses, minimum) is save

    @pytest.mark.parametrize("content", [None, "not json", "[]"])
    def test_unreadable_docker_report_is_unknown(self, tmp_path, content):
        report = tmp_path / "docker-build-report.json"
        if content is not None:
            report.write_text(content)
        assert ccache_misses(report) is None

    @pytest.mark.parametrize(
        ("records", "misses"),
        [
            (["hit", "hit"], 0),
            (["hit", "miss-header-changed", "miss-first-seen", "miss", "cache-trimmed"], 3),
            (["miss-cache-evicted"], 1),
            (["cache-trimmed"], None),
            ([], None),
        ],
    )
    def test_moccache_misses_from_stats_log(self, tmp_path, records, misses):
        lines = [f"{kind}\t/src/a.h\t1700000000.000\t/build\t" for kind in records]
        (tmp_path / "stats.log").write_text("".join(f"{line}\n" for line in lines))
        assert moccache_misses(tmp_path) == misses

    def test_missing_moccache_stats_are_unknown(self, tmp_path):
        assert moccache_misses(tmp_path) is None

    @pytest.mark.parametrize(("value", "parsed"), [("20", 20), ("", 0), (" 5 ", 5), ("x", 0)])
    def test_parse_min_misses(self, value, parsed):
        assert parse_min_misses(value) == parsed


class TestSavePlan:
    """save-plan picks the snapshot and cache keys that save-build-cache uploads or saves."""

    @pytest.fixture
    def workspace(self, tmp_path, monkeypatch, gh_output, gh_env):
        workspace = tmp_path / "workspace"
        (workspace / ".cache" / "ccache").mkdir(parents=True)
        (workspace / ".cache" / "ccache" / "object").write_text("o")
        (workspace / ".cache" / "moccache").mkdir()
        (workspace / ".cache" / "moccache" / "stats.log").write_text(
            "miss-first-seen\tx.h\t1\t/b\t\n" * 25
        )
        runner_temp = tmp_path / "runner-temp"
        runner_temp.mkdir()
        env = {
            "GITHUB_WORKSPACE": str(workspace),
            "RUNNER_TEMP": str(runner_temp),
            "QGC_PR_CACHE_SAVE_MIN_MISSES": "20",
            "QGC_CCACHE_KEY": "ccache-key",
            "QGC_MOCCACHE_KEY": "moccache-key",
        }
        for name, value in env.items():
            monkeypatch.setenv(name, value)
        return workspace

    def _plan(self, *argv: str, ccache=None):
        with patch("ci.cache.ccache_helper.ccache_stats", return_value=ccache):
            assert main(["save-plan", *argv]) == 0

    @pytest.mark.parametrize(
        ("event", "ccache_key"),
        [("pull_request", ""), ("push", "ccache-key"), ("merge_group", "ccache-key")],
    )
    def test_keys_follow_each_cache_decision(
        self, workspace, monkeypatch, gh_output, gh_env, event, ccache_key
    ):
        monkeypatch.setenv("GITHUB_EVENT_NAME", event)
        self._plan(ccache={"cache_miss": 6})
        assert read_github_file(gh_output) == {
            "artifact_path": "",
            "ccache_key": ccache_key,
            "moccache_key": "moccache-key",
        }
        assert read_github_file(gh_env) == {"QGC_BUILD_CACHE_SAVED": "true"}

    @pytest.mark.parametrize(
        ("event", "argv", "evicts"),
        [
            ("push", [], True),
            ("pull_request", [], False),  # six misses: this cache is not saved
            ("push", ["--docker-report", "report.json"], False),
            ("push", ["--evict-older-than", ""], False),
        ],
    )
    def test_only_a_saved_host_cache_drops_unused_objects(
        self, workspace, monkeypatch, event, argv, evicts
    ):
        monkeypatch.setenv("GITHUB_EVENT_NAME", event)
        monkeypatch.setenv("QGC_CCACHE_EVICT_OLDER_THAN", "3d")
        monkeypatch.setattr(ccache_helper.shutil, "which", lambda _: "ccache")
        calls = []

        def run(command):
            calls.append(command)
            return subprocess.CompletedProcess(command, 0, "Removed files: 4\n", "")

        monkeypatch.setattr(ccache_helper, "run_captured", run)
        self._plan(*argv, ccache={"cache_miss": 6})
        assert calls == ([["ccache", "--evict-older-than", "3d"]] if evicts else [])

    @pytest.mark.parametrize(("event", "evicts"), [("push", True), ("pull_request", False)])
    def test_only_a_saved_moc_cache_drops_unused_entries(
        self, workspace, monkeypatch, event, evicts
    ):
        moccache = workspace / ".cache/moccache"
        (moccache / "stats.log").write_text("hit\tx.h\t1\t/b\t\n")
        now = time.time()
        for name, age in (("aa/unused", ccache_helper.UNUSED_ENTRY_SECONDS + 60), ("bb/used", 60)):
            manifest = moccache / name / "manifest"
            manifest.parent.mkdir(parents=True)
            manifest.write_text("")
            os.utime(manifest, (now - age, now - age))
        monkeypatch.setenv("GITHUB_EVENT_NAME", event)
        self._plan()
        assert (moccache / "aa/unused").exists() is not evicts
        assert (moccache / "bb/used").exists()

    def test_failed_eviction_only_warns(self, workspace, monkeypatch, gh_output, capsys):
        monkeypatch.setenv("GITHUB_EVENT_NAME", "push")
        monkeypatch.setenv("QGC_CCACHE_EVICT_OLDER_THAN", "3d")
        monkeypatch.setattr(ccache_helper.shutil, "which", lambda _: "ccache")
        monkeypatch.setattr(
            ccache_helper,
            "run_captured",
            lambda command: subprocess.CompletedProcess(command, 1, "", "broken"),
        )
        self._plan()
        assert "::warning::Could not evict unused ccache objects: broken" in capsys.readouterr().out
        assert read_github_file(gh_output)["ccache_key"] == "ccache-key"

    def test_failed_decision_still_writes_both_keys(
        self, workspace, monkeypatch, gh_output, capsys
    ):
        monkeypatch.setenv("GITHUB_EVENT_NAME", "pull_request")
        with patch("ci.cache.ccache_helper.ccache_stats", side_effect=RuntimeError("broken")):
            assert main(["save-plan"]) == 0
        assert "::warning::Cache save decision failed, saving both caches: broken" in (
            capsys.readouterr().out
        )
        assert read_github_file(gh_output)["ccache_key"] == "ccache-key"
        assert read_github_file(gh_output)["moccache_key"] == "moccache-key"

    def test_docker_report_supplies_the_compiler_misses(
        self, workspace, monkeypatch, gh_output, tmp_path
    ):
        report = tmp_path / "docker-build-report.json"
        report.write_text(json.dumps({"ccache": _DOCKER_SHOW_STATS}))
        monkeypatch.setenv("GITHUB_EVENT_NAME", "pull_request")
        monkeypatch.setenv("INPUT_DOCKER_REPORT", str(report))
        with patch("ci.cache.ccache_helper.ccache_stats") as host_stats:
            assert main(["save-plan"]) == 0
        host_stats.assert_not_called()
        assert read_github_file(gh_output)["ccache_key"] == ""

    def test_artifact_snapshot_packs_both_caches(self, workspace, monkeypatch, gh_output):
        monkeypatch.setenv("GITHUB_EVENT_NAME", "push")
        monkeypatch.setenv("QGC_BUILD_CACHE_ARTIFACT", "true")
        self._plan()
        outputs = read_github_file(gh_output)
        # The keys stay set: the action saves them only when the upload fails.
        assert outputs["ccache_key"] == "ccache-key"
        archive = Path(outputs["artifact_path"])
        assert archive.parent.parent == Path(os.environ["RUNNER_TEMP"])
        with tarfile.open(archive) as tar:
            assert sorted(tar.getnames()) == [
                ".cache/ccache/object",
                ".cache/moccache/stats.log",
            ]
