"""Exercise simulator lifecycle and QGC success-marker validation without Xcode."""

import json
import os
import plistlib
import subprocess
import time
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from ci.ios import ios_boot_test
from ci.ios.ios_boot_test import (
    DEFAULT_TOTAL_TIMEOUT,
    HOST_LOG_PREDICATE,
    LOG_SHOW_TIMEOUT,
    MAX_BOOT_ATTEMPTS,
    MAX_BOOT_TIMEOUT,
    boot_test,
    main,
    select_device,
)

DEVICES = {
    "devices": {
        "com.apple.CoreSimulator.SimRuntime.iOS-18-5": [
            {"name": "iPhone 16", "isAvailable": True, "deviceTypeIdentifier": "iphone16"}
        ]
    }
}
SUCCESS = "Simple boot test completed"


@pytest.fixture
def app(tmp_path):
    path = tmp_path / "QGC.app"
    path.mkdir()
    (path / "Info.plist").write_bytes(plistlib.dumps({"CFBundleIdentifier": "org.qgc"}))
    return path


@pytest.fixture(autouse=True)
def crash_reports(tmp_path, monkeypatch):
    """Point crash-report collection at an empty directory instead of the user's reports."""
    path = tmp_path / "DiagnosticReports"
    path.mkdir()
    monkeypatch.setattr(ios_boot_test, "CRASH_REPORT_DIR", path)
    return path


def _args(command):
    """simctl arguments, or the whole command for the host's log show."""
    return tuple(command[2:]) if command[:2] == ["xcrun", "simctl"] else tuple(command)


@pytest.fixture
def simulator():
    responses = {}
    devices = iter(("uuid-1", "uuid-2"))

    def run(command, **kwargs):
        args = _args(command)
        if args in responses:
            response = responses[args]
            if isinstance(response, Exception):
                raise response
            stdout, stderr = response
        elif args[0] == "list":
            stdout, stderr = json.dumps(DEVICES), ""
        elif args[0] == "create":
            stdout, stderr = next(devices), "create warning\n"
        elif args[0] == "launch":
            stdout, stderr = "", SUCCESS
        else:
            stdout, stderr = "", ""
        return subprocess.CompletedProcess(command, 0, stdout=stdout, stderr=stderr)

    with patch("ci.ios.ios_boot_test.subprocess.run", side_effect=run) as process:
        yield process, responses


def commands(process):
    return [_args(call.args[0]) for call in process.call_args_list]


def log_show(predicate):
    return ("log", "show", "--last", "10m", "--style", "compact", "--predicate", predicate)


def launch_command(device):
    return (
        "launch",
        "--console",
        "--terminate-running-process",
        device,
        "org.qgc",
        "--simple-boot-test",
        "--logging",
        "Main,API.QGCApplication,Video.VideoManager,Video.GStreamer",
        "--log-output",
    )


def test_missing_runtime_fails():
    with pytest.raises(RuntimeError, match="No available"):
        select_device({"devices": {}})


@pytest.mark.parametrize(
    ("arch", "runtime"), [("x86_64", "iOS-18-5"), ("arm64", "iOS-26-2"), ("", "iOS-26-2")]
)
def test_simulator_runtime_supports_the_app_architecture(app, tmp_path, simulator, arch, runtime):
    process, responses = simulator
    newest = "com.apple.CoreSimulator.SimRuntime.iOS-26-2"
    ((supported, phones),) = DEVICES["devices"].items()
    devices = {"devices": {newest: phones, supported: phones}}
    runtimes = {
        "runtimes": [
            {"identifier": newest, "supportedArchitectures": ["arm64"]},
            {"identifier": supported, "supportedArchitectures": ["arm64", "x86_64"]},
        ]
    }
    responses[("list", "devices", "available", "--json")] = (json.dumps(devices), "")
    responses[("list", "runtimes", "--json")] = (json.dumps(runtimes), "")

    boot_test(app, tmp_path / "log", arch=arch)
    (create,) = (command for command in commands(process) if command[0] == "create")
    assert create[-1].endswith(runtime)


def _self_test_failure(milliseconds: int) -> str:
    return f"GStreamer self-test failed 4 check(s) in {milliseconds} ms\nSimple boot test failed\n"


def test_self_test_that_stalls_on_every_simulator_fails(app, tmp_path, simulator):
    _, responses = simulator
    for device in ("uuid-1", "uuid-2"):
        responses[launch_command(device)] = ("", _self_test_failure(92_400))
    with pytest.raises(RuntimeError, match="successful"):
        boot_test(app, tmp_path / "log")


@pytest.mark.parametrize(
    "diagnostic_failure",
    [
        subprocess.TimeoutExpired("list", 30, output=b"partial device state"),
        subprocess.CalledProcessError(1, "list", stderr="device state error"),
        OSError("simctl unavailable"),
    ],
)
@pytest.mark.parametrize("attempts", [1, 2])
def test_diagnostic_failure_does_not_mask_or_block_recovery(
    app, tmp_path, simulator, diagnostic_failure, attempts
):
    process, responses = simulator
    failure = subprocess.TimeoutExpired("bootstatus", 600, output=b"original boot failure")
    responses[("bootstatus", "uuid-1", "-b")] = failure
    responses[("list", "devices", "--json")] = diagnostic_failure
    log = tmp_path / "log"
    if attempts == 1:
        with pytest.raises(subprocess.TimeoutExpired) as raised:
            boot_test(app, log, boot_attempts=attempts)
        assert raised.value is failure
    else:
        boot_test(app, log, boot_attempts=attempts)
    assert ("delete", "uuid-1") in commands(process)
    text = log.read_text()
    assert "original boot failure" in text
    assert str(diagnostic_failure) in text
    assert "Simulator state collection failed" in text
    if attempts > 1:
        assert SUCCESS in text


@pytest.mark.parametrize("phase", ["bootstatus", "install", "launch"])
def test_cleanup_failures_preserve_original_failure(app, tmp_path, simulator, phase):
    process, responses = simulator
    original = subprocess.TimeoutExpired(phase, 600, output=b"original failure")
    command = {
        "bootstatus": ("bootstatus", "uuid-1", "-b"),
        "install": ("install", "uuid-1", str(app)),
        "launch": launch_command("uuid-1"),
    }[phase]
    responses[command] = original
    responses[("shutdown", "uuid-1")] = subprocess.TimeoutExpired(
        "shutdown", 30, output=b"shutdown hung"
    )
    responses[("delete", "uuid-1")] = subprocess.CalledProcessError(
        1, "delete", stderr="delete refused"
    )
    log = tmp_path / "log"
    with pytest.raises(subprocess.TimeoutExpired) as raised:
        boot_test(app, log)
    assert raised.value is original
    calls = commands(process)
    assert calls[-2:] == [("shutdown", "uuid-1"), ("delete", "uuid-1")]
    assert sum(command[0] == "create" for command in calls) == 1
    text = log.read_text()
    for output in ("original failure", "shutdown hung", "delete refused"):
        assert output in text
    assert ("could not be deleted" in text) == (phase != "launch")


@pytest.mark.parametrize(
    "failure,annotation",
    [
        (
            subprocess.TimeoutExpired("delete", 60, output=b"delete hung"),
            "timed out after 60 seconds",
        ),
        (OSError("delete hung\n50% done"), "delete hung%0A50%25 done"),
    ],
)
@pytest.mark.parametrize("shutdown_fails", [False, True])
def test_cleanup_failure_after_app_success_warns(
    app, tmp_path, simulator, capsys, failure, annotation, shutdown_fails
):
    process, responses = simulator
    if shutdown_fails:
        responses[("shutdown", "uuid-1")] = subprocess.TimeoutExpired("shutdown", 60)
    responses[("delete", "uuid-1")] = failure
    log = tmp_path / "log"
    boot_test(app, log)
    assert sum(command[0] == "create" for command in commands(process)) == 1
    text = log.read_text()
    for expected in (SUCCESS, "delete hung", "cleanup failed after a successful boot test"):
        assert expected in text
    warnings = [line for line in capsys.readouterr().out.splitlines() if line.startswith("::")]
    assert len(warnings) == 1
    assert warnings[0].startswith(
        "::warning::iOS simulator cleanup failed after a successful boot test: "
    )
    assert annotation in warnings[0]


def test_missing_simctl_during_boot_is_not_retried(app, tmp_path, simulator):
    process, responses = simulator
    responses[("boot", "uuid-1")] = FileNotFoundError("xcrun missing")
    with pytest.raises(FileNotFoundError, match="xcrun missing"):
        boot_test(app, tmp_path / "log")
    calls = commands(process)
    assert sum(command[0] == "create" for command in calls) == 1
    assert calls[-2:] == [("shutdown", "uuid-1"), ("delete", "uuid-1")]


@pytest.mark.parametrize(
    "option,value",
    [
        ("--timeout", "0"),
        ("--boot-timeout", "-1"),
        ("--boot-timeout", str(MAX_BOOT_TIMEOUT + 1)),
        ("--boot-attempts", "0"),
        ("--boot-attempts", str(MAX_BOOT_ATTEMPTS + 1)),
        ("--boot-attempts", "1.5"),
        ("--total-timeout", "0"),
    ],
)
def test_invalid_cli_options_fail_before_subprocesses(option, value, capsys):
    with (
        patch("ci.ios.ios_boot_test.subprocess.run") as process,
        pytest.raises(SystemExit) as raised,
    ):
        main(["--app", "app", "--log", "log", option, value])
    assert raised.value.code == 2
    assert "error:" in capsys.readouterr().err
    process.assert_not_called()


def test_failed_attempt_keeps_only_this_runs_app_crash_reports(
    app, tmp_path, simulator, crash_reports
):
    _, responses = simulator
    responses[launch_command("uuid-1")] = ("Simple boot test failed", "")
    (crash_reports / "QGC-2026-10-23-120000.ips").write_text("crashed")
    (crash_reports / "Other-2026-10-23-120000.ips").write_text("another app")
    old = crash_reports / "QGC-2026-01-01-120000.crash"
    old.write_text("an earlier crash")
    os.utime(old, (time.time() - 3600, time.time() - 3600))
    log = tmp_path / "log"

    with pytest.raises(RuntimeError):
        boot_test(app, log)

    assert sorted(path.name for path in tmp_path.glob("log-*.ips")) == [
        "log-QGC-2026-10-23-120000.ips"
    ]
    assert not list(tmp_path.glob("log-*.crash"))
    assert "Saved crash report QGC-2026-10-23-120000.ips" in log.read_text()


@pytest.mark.parametrize(
    ("failure", "expected"),
    [
        (OSError("log unavailable"), "log failed: log unavailable"),
        (
            subprocess.TimeoutExpired("log", LOG_SHOW_TIMEOUT, output=b"partial log\n"),
            "timed out after 60s",
        ),
    ],
)
def test_diagnostic_log_failures_keep_the_original_failure(
    app, tmp_path, simulator, failure, expected
):
    _, responses = simulator
    original = subprocess.CalledProcessError(1, "install", stderr="install refused")
    responses[("install", "uuid-1", str(app))] = original
    responses[log_show(HOST_LOG_PREDICATE)] = failure
    log = tmp_path / "log"

    with pytest.raises(subprocess.CalledProcessError) as raised:
        boot_test(app, log, boot_attempts=1)

    assert raised.value is original
    assert expected in log.read_text()
    host = tmp_path / "log-attempt1-coresimulator.log"
    assert host.exists() == isinstance(failure, subprocess.TimeoutExpired)
    if host.exists():
        assert host.read_text() == "partial log\n"


def test_spent_budget_caps_timeouts_and_stops_retries(app, tmp_path, simulator, monkeypatch):
    process, responses = simulator
    responses[("bootstatus", "uuid-1", "-b")] = subprocess.TimeoutExpired("bootstatus", 1)
    readings = iter([0.0])
    clock = SimpleNamespace(monotonic=lambda: next(readings, 1600.0), time=time.time)
    monkeypatch.setattr(ios_boot_test, "time", clock)
    log = tmp_path / "log"

    with pytest.raises(subprocess.TimeoutExpired):
        boot_test(app, log)

    calls = process.call_args_list
    assert sum(_args(call.args[0])[0] == "create" for call in calls) == 1
    for call in calls:
        if _args(call.args[0])[0] in ("create", "boot", "bootstatus"):
            assert call.kwargs["timeout"] == 1
    assert f"Not retrying because the {DEFAULT_TOTAL_TIMEOUT}s budget is spent" in log.read_text()


def test_main_annotates_the_failing_phase_and_attempt(app, tmp_path, simulator, gh_summary, capsys):
    _, responses = simulator
    for device in ("uuid-1", "uuid-2"):
        responses[("install", device, str(app))] = subprocess.TimeoutExpired(
            ["xcrun", "simctl", "install"], 600, output="".join(f"copying {n}\n" for n in range(30))
        )
    log = tmp_path / "ios-boot-test" / "ios-boot-test.log"

    assert main(["--app", str(app), "--log", str(log)]) == 1

    captured = capsys.readouterr()
    errors = [line for line in captured.out.splitlines() if line.startswith("::error")]
    assert errors == [
        "::error::iOS simulator boot test failed during install (attempt 2/2): TimeoutExpired: "
        "Command '['xcrun', 'simctl', 'install']' timed out after 600 seconds"
    ]
    assert "Traceback" in captured.err
    summary = gh_summary.read_text()
    assert summary.startswith(
        "### Boot test\n\n| Item | Value |\n| --- | --- |\n"
        "| Result | failed during install (attempt 2/2) |\n| App | `QGC.app` |\n"
        "| Simulator | iphone16 (iOS-18-5) |\n| Attempts | 2/2 |\n| Duration | "
    )
    details = summary[summary.index("<details><summary>Last 40 lines of the boot log</summary>") :]
    lines = log.read_text().splitlines()
    assert lines[-1] in details
    assert f"\n{lines[-41]}\n" not in details
    assert summary.endswith("</details>\n\n")


def test_main_summarizes_a_passing_boot(app, tmp_path, simulator, gh_summary, capsys):
    assert main(["--app", str(app), "--log", str(tmp_path / "log")]) == 0
    summary = gh_summary.read_text()
    assert "| Result | passed |\n" in summary
    assert "| Attempts | 1/2 |\n" in summary
    assert "<details>" not in summary
    assert "::error" not in capsys.readouterr().out


def test_main_annotation_escapes_line_breaks(capsys):
    with patch("ci.ios.ios_boot_test.boot_test", side_effect=RuntimeError("stalled\n50% done")):
        assert main(["--app", "app", "--log", "log"]) == 1
    errors = [line for line in capsys.readouterr().out.splitlines() if line.startswith("::")]
    assert errors == [
        "::error::iOS simulator boot test failed during setup: RuntimeError: stalled%0A50%25 done"
    ]
