"""Tests for android_boot_test.py helpers."""

from __future__ import annotations

import re
import subprocess
from pathlib import Path
from typing import TYPE_CHECKING, Any
from unittest.mock import patch

from ci.android import android_boot_test as mod

from ..._helpers import get_step, get_steps, load_action

if TYPE_CHECKING:
    import pytest


def _cp(stdout: bytes, returncode: int = 0) -> subprocess.CompletedProcess[bytes]:
    return subprocess.CompletedProcess(
        args=["adb"], returncode=returncode, stdout=stdout, stderr=b""
    )


def test_extract_logcat_timestamp_parses_expected_prefix() -> None:
    line = "02-24 10:00:00.123 I/Tag( 123): hello"
    assert mod._extract_logcat_timestamp(line) == "02-24 10:00:00.123"
    assert mod._extract_logcat_timestamp("not a log line") is None


def test_app_running_from_process_table_matches_package_and_suffix() -> None:
    process_table = "\n".join(
        [
            "u0_a100 1234 567 0 0 S com.example.other",
            "u0_a101 4321 567 0 0 S org.mavlink.qgroundcontrol:qt",
        ]
    )
    assert mod.app_running_from_process_table("org.mavlink.qgroundcontrol", process_table) is True
    assert mod.app_running_from_process_table("org.mavlink.missing", process_table) is False


def test_logcat_poller_emits_each_line_once_even_when_it_arrives_late() -> None:
    responses = iter(
        [
            _cp(b"03-01 00:00:05.000 I/Tag( 1): one\n03-01 00:00:05.200 I/Tag( 1): two\n"),
            _cp(
                b"03-01 00:00:05.200 I/Tag( 1): two\n03-01 00:00:05.100 I/Tag( 1): late\n"
                b"03-01 00:00:05.300 I/Tag( 1): three\n"
            ),
        ]
    )
    observed_cmds: list[list[str]] = []

    def fake_run_command(cmd: list[str], **_kwargs: object) -> subprocess.CompletedProcess[bytes]:
        observed_cmds.append(cmd)
        return next(responses)

    with patch.object(mod, "run_command", side_effect=fake_run_command):
        poller = mod.LogcatPoller()
        content1, delta1 = poller.poll()
        content2, delta2 = poller.poll()

    def messages(content: str) -> list[str]:
        return [line.rsplit(" ", 1)[-1] for line in content.splitlines()]

    assert messages(content1) == messages(delta1) == ["one", "two"]
    assert messages(delta2) == ["late", "three"]
    assert messages(content2) == ["one", "two", "late", "three"]
    assert observed_cmds[1][-2:] == ["-T", "02-29 23:59:55.200"]


_APP_PATTERN = re.compile(r"QGroundControl")
_LAUNCH_PATTERN = re.compile(r"ActivityManager.*START.*qgroundcontrol")
_CRASH_SIG = re.compile(r"FATAL EXCEPTION")
_CRASH_CTX = re.compile(r"qgroundcontrol")
_CRASH_LOG = re.compile(r"FATAL|qgroundcontrol")


def _make_run_command(
    canned: dict[tuple[str, ...], subprocess.CompletedProcess[bytes]],
    default: subprocess.CompletedProcess[bytes] | None = None,
):
    def fake(cmd: list[str], **_kwargs: object) -> subprocess.CompletedProcess[bytes]:
        key = tuple(cmd)
        for k, resp in canned.items():
            if key[: len(k)] == k:
                return resp
        return default or _cp(b"")

    return fake


class TestWaitForAdbReady:
    def test_returns_false_when_timeout_expires(self) -> None:
        canned = {("adb", "get-state"): _cp(b"unauthorized\n", returncode=1)}
        clock = iter([0.0, 0.5, 1.0, 1.5, 6.0])  # final value exceeds the 5s deadline
        with (
            patch.object(mod, "run_command", side_effect=_make_run_command(canned)),
            patch.object(mod.time, "sleep", lambda *_: None),
            patch.object(mod.time, "monotonic", side_effect=lambda: next(clock)),
        ):
            assert mod.wait_for_adb_ready(timeout=5) is False

    def test_probes_time_out_and_count_as_not_ready(self) -> None:
        calls: list[tuple[list[str], object]] = []

        def hung(cmd: list[str], **kwargs: object) -> subprocess.CompletedProcess[bytes]:
            calls.append((cmd, kwargs.get("timeout")))
            raise subprocess.TimeoutExpired(cmd, mod.ADB_PROBE_TIMEOUT_SECONDS)

        with patch.object(mod, "run_command", side_effect=hung):
            assert mod.adb_ready() is False
        assert calls == [(["adb", "get-state"], mod.ADB_PROBE_TIMEOUT_SECONDS)]

    def test_starts_the_adb_server_before_polling(self, capsys: pytest.CaptureFixture[str]) -> None:
        calls: list[tuple[list[str], object]] = []
        ready = _make_run_command(
            {
                ("adb", "get-state"): _cp(b"device\n"),
                ("adb", "shell", "getprop", "sys.boot_completed"): _cp(b"1\n"),
            }
        )

        def fake(cmd: list[str], **kwargs: object) -> subprocess.CompletedProcess[bytes]:
            calls.append((cmd, kwargs.get("timeout")))
            if cmd == ["adb", "start-server"]:
                raise subprocess.TimeoutExpired(cmd, mod.ADB_PROBE_TIMEOUT_SECONDS)
            return ready(cmd)

        with patch.object(mod, "run_command", side_effect=fake):
            assert mod.wait_for_adb_ready(timeout=5) is True
        assert [cmd for cmd, _ in calls][:2] == [["adb", "start-server"], ["adb", "get-state"]]
        assert {timeout for _, timeout in calls} == {mod.ADB_PROBE_TIMEOUT_SECONDS}
        assert "::warning::adb start-server timed out" in capsys.readouterr().out


def test_defaults_are_the_emulator_actions_settings(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("RUNNER_TEMP", "/runner/temp")
    args = mod.parse_args(["--apk", "qgc.apk"])
    assert args.log_output == Path("/runner/temp/qgc_emulator_boot.log")
    assert (args.timeout, args.launch_retries, args.exit_timeout) == (120, 2, 30)
    assert (args.install_retries, args.install_retry_delay) == (4, 5)
    assert args.adb_ready_timeout == 60
    action = get_step(get_steps(load_action("android-emulator-test")), "Emulator Boot Test")
    script = action["with"]["script"]
    assert script.startswith(
        'python3 tools/ci/android/android_boot_test.py --apk "$APK_PATH" --package "$APP_PACKAGE"; status=$?;'
    )
    assert script.index("android_collect_diagnostics.py --adb") < script.index("pkill")
    # The action runs each line in a shell of its own.
    assert "\n" not in script
    assert script.endswith("; exit $status")


def test_failure_report_tolerates_a_hung_logcat(capsys: pytest.CaptureFixture[str]) -> None:
    def hung(cmd: list[str], **kwargs: object) -> subprocess.CompletedProcess[bytes]:
        assert kwargs["timeout"] == mod.LOGCAT_TIMEOUT_SECONDS
        raise subprocess.TimeoutExpired(cmd, mod.LOGCAT_TIMEOUT_SECONDS)

    with patch.object(mod, "run_command", side_effect=hung):
        assert mod.read_logcat() == ""
    assert "::warning::adb logcat timed out" in capsys.readouterr().out


def test_every_command_is_bounded() -> None:
    with patch.object(mod, "run_bytes", return_value=_cp(b"")) as run:
        mod.get_process_table()
        mod.install_with_retries(Path("qgc.apk"), retries=1, retry_delay=0)
    assert [call.kwargs["timeout"] for call in run.call_args_list] == [
        mod.ADB_COMMAND_TIMEOUT_SECONDS,
        mod.ADB_INSTALL_TIMEOUT_SECONDS,
    ]


def test_a_hung_install_is_retried_once(capsys: pytest.CaptureFixture[str]) -> None:
    hung = subprocess.TimeoutExpired(["adb", "install"], mod.ADB_INSTALL_TIMEOUT_SECONDS)
    failed = _cp(b"", returncode=1)

    def install(*results: object) -> tuple[bool, int]:
        with (
            patch.object(mod, "run_command", side_effect=results) as run,
            patch.object(mod.time, "sleep", lambda *_: None),
        ):
            return mod.install_with_retries(Path("qgc.apk"), 4, 5), run.call_count

    assert install(hung, _cp(b"Success")) == (True, 2)
    assert (
        "::warning::adb install attempt 1/4 failed. adb did not respond within 90s: adb install"
        in capsys.readouterr().out
    )
    assert install(hung, hung) == (False, 2)
    assert install(failed, failed, failed, failed) == (False, 4)


def test_a_frozen_emulator_fails_with_the_command_that_hung(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    def hung(cmd: list[str], **_kwargs: object) -> subprocess.CompletedProcess[bytes]:
        raise subprocess.TimeoutExpired(cmd, mod.ADB_COMMAND_TIMEOUT_SECONDS)

    with (
        patch.object(mod, "wait_for_adb_ready", return_value=True),
        patch.object(mod, "install_with_retries", return_value=True),
        patch.object(mod, "run_command", side_effect=hung),
        patch.object(mod.time, "sleep", lambda *_: None),
    ):
        exit_code = mod.main(["--apk", "qgc.apk", "--log-output", str(tmp_path / "boot.log")])
    assert exit_code == 1
    assert (
        "::error::adb did not respond within 60s: "
        "adb shell am force-stop org.mavlink.qgroundcontrol\n"
    ) in capsys.readouterr().out


class TestRunBootAttempt:
    def _run(self, logcat: list[str], processes: list[bool]):
        """Run an attempt that reads each logcat delta in turn while the process table says *processes*."""
        content: list[str] = []

        def poll(_self):
            delta = logcat.pop(0) if logcat else ""
            content.append(delta)
            return "\n".join(content), delta

        with (
            patch.object(mod, "run_command", return_value=_cp(b"")),
            patch.object(mod.LogcatPoller, "poll", poll),
            patch.object(mod, "get_process_table", return_value=""),
            patch.object(mod, "app_running_from_process_table", side_effect=processes),
            patch.object(mod.time, "sleep", lambda *_: None),
        ):
            return mod.run_boot_attempt(**self._kwargs())

    def test_a_running_app_must_log_the_completion_marker(self) -> None:
        ok, reason, notice, _, _ = self._run(["QGroundControl launch"], [True, True, True])
        assert ok is False
        assert reason == (
            "QGroundControl is running but did not log 'Simple boot test completed' within 3s"
        )
        assert notice is not None
        assert "-C .github/actions/android-emulator-test/boot-test.cmake" in notice

    def test_passes_once_the_completion_marker_follows_the_launch(self) -> None:
        ok, reason, _, _, _ = self._run(
            ["QGroundControl launch", "Simple boot test completed - Main"], [True, True, True]
        )
        assert (ok, reason) == (True, None)

    def test_fails_when_qgc_reports_a_failed_boot_test(self) -> None:
        ok, reason, _, content, _ = self._run(
            [
                "QGroundControl launch",
                "Warning: rtph264depay missing - Video.GStreamer.SelfTest - (run:12)\n"
                "Critical: Simple boot test failed - Main - (main:48)",
            ],
            [True, True, True],
        )
        assert (ok, reason) == (False, "QGroundControl's simple boot test failed")
        assert "Video.GStreamer.SelfTest" in content

    def test_fails_when_the_app_exits_without_the_completion_marker(self) -> None:
        kwargs = self._kwargs()
        kwargs["timeout"] = 10
        with (
            patch.object(mod, "run_command", return_value=_cp(b"")),
            patch.object(
                mod.LogcatPoller,
                "poll",
                return_value=("QGroundControl launch", "QGroundControl launch"),
            ),
            patch.object(mod, "get_process_table", return_value=""),
            patch.object(mod, "app_running_from_process_table", side_effect=[True] + [False] * 9),
            patch.object(mod.time, "sleep", lambda *_: None),
        ):
            ok, reason, _, _, log_pattern = mod.run_boot_attempt(**kwargs)
        assert ok is False
        assert reason == "App process exited before logging 'Simple boot test completed'"
        assert log_pattern is _CRASH_LOG

    def _kwargs(self) -> dict[str, Any]:
        return {
            "package_name": "org.mavlink.qgroundcontrol",
            "timeout": 3,
            "app_launch_pattern": _LAUNCH_PATTERN,
            "app_log_pattern": _APP_PATTERN,
            "crash_signature_pattern": _CRASH_SIG,
            "crash_context_pattern": _CRASH_CTX,
            "crash_log_pattern": _CRASH_LOG,
        }

    def _attempt(self, logcat: bytes, monkey_exit: int = 0):
        """Run an attempt whose every logcat read returns *logcat*; other commands print nothing."""
        canned = {
            ("adb", "shell", "monkey"): _cp(b"", returncode=monkey_exit),
            ("adb", "logcat", "-c"): _cp(b""),
            ("adb", "logcat"): _cp(logcat),
        }
        with (
            patch.object(mod, "run_command", side_effect=_make_run_command(canned)),
            patch.object(mod.time, "sleep", lambda *_: None),
        ):
            return mod.run_boot_attempt(**self._kwargs())

    def test_returns_failure_when_monkey_launch_exits_nonzero(self) -> None:
        ok, reason, notice, _, _ = self._attempt(b"some logcat\n", monkey_exit=1)
        assert ok is False
        assert reason is not None and "monkey" in reason
        assert notice is None

    def test_returns_failure_when_crash_detected_in_logcat(self) -> None:
        crash_line = b"02-24 10:00:00.000 E/AndroidRuntime( 1): FATAL EXCEPTION qgroundcontrol\n"
        ok, reason, _, _, log_pattern = self._attempt(crash_line)
        assert ok is False
        assert reason == "Crash detected during boot test"
        assert log_pattern is _CRASH_LOG

    def test_returns_failure_on_timeout_with_no_app_activity(self) -> None:
        ok, reason, notice, _, _ = self._attempt(b"")
        assert ok is False
        assert reason is not None and "timed out" in reason
        assert notice is None


def test_failure_annotation_quotes_the_boot_test_report(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    logcat = (
        "10-31 03:21:22.448 W/QGroundControl( 1234): Warning: rtph264depay missing - "
        "Video.GStreamer.SelfTest - (run:12)\n"
        "10-31 03:21:22.449 E/QGroundControl( 1234): Critical: Simple boot test failed - Main - "
        "(main:48)"
    )
    attempt = (False, "QGroundControl's simple boot test failed", None, logcat, _APP_PATTERN)
    with (
        patch.object(mod, "wait_for_adb_ready", return_value=True),
        patch.object(mod, "install_with_retries", return_value=True),
        patch.object(mod, "grant_all_files_access") as grant,
        patch.object(mod, "run_boot_attempt", return_value=attempt) as run_attempt,
        patch.object(mod, "read_logcat", return_value="first attempt's whole logcat"),
        patch.object(mod.time, "sleep", lambda *_: None),
    ):
        exit_code = mod.main(["--apk", "qgc.apk", "--log-output", str(tmp_path / "boot.log")])
    assert exit_code == 1
    grant.assert_called_once_with("org.mavlink.qgroundcontrol")
    assert run_attempt.call_count == 2
    out = capsys.readouterr().out
    assert (
        "::error::QGroundControl's simple boot test failed%0A"
        "10-31 03:21:22.448 W/QGroundControl( 1234): Warning: rtph264depay missing - "
        "Video.GStreamer.SelfTest - (run:12)%0A"
        "10-31 03:21:22.449 E/QGroundControl( 1234): Critical: Simple boot test failed - Main - "
        "(main:48)\n"
    ) in out
    assert (tmp_path / "boot.log").read_text() == (
        f"first attempt's whole logcat\n===== Attempt 2 =====\n{logcat}"
    )


# Logcat lines in LogcatPoller's `-v time` format from QGC's crash at exit on the emulator.
_COMPLETED = (
    "10-31 07:42:06.713 I/QGroundControl_unittest_9653( 9653):      1.532 Simple boot test "
    "completed - Main - (main:51)"
)
_RETURNED = (
    "10-31 07:42:06.734 I/QGroundControl_unittest_9653( 9653):      1.553 main() returned 0 - "
    "default - (unknown:0)"
)
_FORTIFY = (
    "10-31 07:42:07.897 F/libc    ( 9653): FORTIFY: pthread_mutex_lock called on a destroyed "
    "mutex (0x7d70d9602c38)"
)
_FATAL_SIGNAL = (
    "10-31 07:42:07.897 F/libc    ( 9653): Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid "
    "9674 (hwuiTask1), pid 9653 (.qgroundcontrol)"
)
_CRASH_DUMP = (
    "10-31 07:42:07.945 I/crash_dump64( 9723): performing dump of process 9653 (target tid = 9674)"
)
_DIED = (
    "10-31 07:42:07.963 I/ActivityManager(  671): Process org.mavlink.qgroundcontrol (pid 9653) "
    "has died: cch CRE"
)
_PROCESS_TABLE = (
    "USER PID PPID VSZ RSS WCHAN ADDR S NAME\n"
    "u0_a217 9653 1388 8677416 6272 0 0 S org.mavlink.qgroundcontrol"
)


class TestWatchAppExit:
    def _watch(self, logcat: list[str], process_tables: list[str], timeout: int = 5):
        """Watch the exit while each poll reads the next logcat delta and `ps -A` the next table."""
        content: list[str] = []

        def poll(_self):
            delta = logcat.pop(0) if logcat else ""
            content.append(delta)
            return "\n".join(content), delta

        with (
            patch.object(mod.LogcatPoller, "poll", poll),
            patch.object(mod, "get_process_table", side_effect=process_tables),
            patch.object(mod.time, "sleep", lambda *_: None),
        ):
            return mod.watch_app_exit(_COMPLETED, timeout)

    def test_reads_what_the_process_logged_as_it_exited(self) -> None:
        crashes, _ = self._watch([_COMPLETED, _RETURNED, _CRASH_DUMP], [_PROCESS_TABLE, ""])
        assert crashes == [_CRASH_DUMP]

    def test_a_process_that_keeps_running_only_warns(
        self, capsys: pytest.CaptureFixture[str]
    ) -> None:
        crashes, _ = self._watch([_COMPLETED], [_PROCESS_TABLE] * 3, timeout=3)
        assert crashes == []
        assert (
            "::warning::QGroundControl (pid 9653) was still running 3s after the boot test"
            in capsys.readouterr().out
        )

    def test_a_hung_adb_only_warns(self, capsys: pytest.CaptureFixture[str]) -> None:
        hung = subprocess.TimeoutExpired(["adb", "shell", "ps", "-A"], 60)
        with patch.object(mod, "get_process_table", side_effect=hung):
            assert mod.watch_app_exit(_COMPLETED, 5) == ([], _COMPLETED)
        assert (
            "::warning::Stopped watching QGroundControl exit: "
            "adb did not respond within 60s: adb shell ps -A"
        ) in capsys.readouterr().out

    def test_without_a_pid_only_warns(self, capsys: pytest.CaptureFixture[str]) -> None:
        with patch.object(mod, "get_process_table") as process_table:
            assert mod.watch_app_exit(_RETURNED, 5) == ([], _RETURNED)
        process_table.assert_not_called()
        assert "::warning::No pid on the 'Simple boot test completed' logcat line" in (
            capsys.readouterr().out
        )


class TestMainWatchesTheExit:
    def _main(self, tmp_path: Path, watch: tuple[list[str], str]) -> tuple[int, Any]:
        attempt = (True, None, None, _COMPLETED, _APP_PATTERN)
        with (
            patch.object(mod, "wait_for_adb_ready", return_value=True),
            patch.object(mod, "install_with_retries", return_value=True),
            patch.object(mod, "grant_all_files_access"),
            patch.object(mod, "run_boot_attempt", return_value=attempt) as run_attempt,
            patch.object(mod, "watch_app_exit", return_value=watch) as watch_exit,
        ):
            exit_code = mod.main(["--apk", "qgc.apk", "--log-output", str(tmp_path / "boot.log")])
        watch_exit.assert_called_once_with(_COMPLETED, mod.EXIT_TIMEOUT_SECONDS)
        return exit_code, run_attempt

    def test_a_crash_at_exit_fails_without_another_attempt(
        self, tmp_path: Path, capsys: pytest.CaptureFixture[str]
    ) -> None:
        logcat = "\n".join([_COMPLETED, _FORTIFY, _FATAL_SIGNAL])
        exit_code, run_attempt = self._main(tmp_path, ([_FORTIFY, _FATAL_SIGNAL], logcat))
        assert exit_code == 1
        assert run_attempt.call_count == 1
        assert (
            f"::error::QGroundControl crashed after completing the boot test%0A{_FORTIFY}%0A"
            f"{_FATAL_SIGNAL}\n"
        ) in capsys.readouterr().out
        assert (tmp_path / "boot.log").read_text() == logcat

    def test_a_clean_exit_passes(self, tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
        logcat = "\n".join([_COMPLETED, _DIED])
        exit_code, _ = self._main(tmp_path, ([], logcat))
        assert exit_code == 0
        assert "Emulator boot test passed for org.mavlink.qgroundcontrol" in (
            capsys.readouterr().out
        )
        assert (tmp_path / "boot.log").read_text() == logcat


_GRANT_COMMAND = [
    "adb",
    "shell",
    "appops",
    "set",
    "--uid",
    "org.mavlink.qgroundcontrol",
    "MANAGE_EXTERNAL_STORAGE",
    "allow",
]


class TestGrantAllFilesAccess:
    def test_a_failed_grant_only_warns(self, capsys: pytest.CaptureFixture[str]) -> None:
        failed = subprocess.CompletedProcess(
            args=_GRANT_COMMAND, returncode=255, stdout=b"", stderr=b"Unknown operation string"
        )
        with patch.object(mod, "run_command", return_value=failed):
            mod.grant_all_files_access("org.mavlink.qgroundcontrol")
        assert (
            "::warning::Cannot grant org.mavlink.qgroundcontrol all-files access: "
            "Unknown operation string"
        ) in capsys.readouterr().out

    def test_a_hung_grant_only_warns(self, capsys: pytest.CaptureFixture[str]) -> None:
        hung = subprocess.TimeoutExpired(_GRANT_COMMAND, mod.ADB_PROBE_TIMEOUT_SECONDS)
        with patch.object(mod, "run_command", side_effect=hung):
            mod.grant_all_files_access("org.mavlink.qgroundcontrol")
        assert "::warning::Granting org.mavlink.qgroundcontrol all-files access timed out" in (
            capsys.readouterr().out
        )
