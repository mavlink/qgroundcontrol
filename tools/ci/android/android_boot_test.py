#!/usr/bin/env python3
"""Run Android emulator boot smoke test for QGroundControl.

Passes only when QGC logs its simple boot test's completion marker, so the APK must launch QGC with
``--simple-boot-test --logging:Main`` (android.yml configures the emulator leg's APK with
android-emulator-test's ``boot-test.cmake``), and its process then exits without crashing. The
defaults are android-emulator-test's settings; it passes only the APK and package.
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
import tempfile
import time
from datetime import datetime, timedelta
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import _bootstrap as _bootstrap
from common.gh_actions import env_default, gh_error, gh_group, gh_notice, gh_warning
from common.proc import output_text, run_bytes, wait_until

# Bounds each readiness probe, so an unresponsive adb server or device cannot outlast the deadline.
ADB_PROBE_TIMEOUT_SECONDS = 20
# The emulator action has already waited for boot. Keep the limits below short enough that a slow boot
# (its 420 s limit) and a frozen emulator still end inside android.yml's 15-minute step, so that the
# error and the adb diagnostics are not lost.
ADB_READY_TIMEOUT_SECONDS = 60
# Failure reports read logcat even when the device never became ready.
LOGCAT_TIMEOUT_SECONDS = 60
# logd can deliver a line after newer ones, so each poll reads this far back again.
LOGCAT_OVERLAP = timedelta(seconds=10)
# Bounds every other command, so a frozen emulator fails the test before the workflow step times out.
ADB_COMMAND_TIMEOUT_SECONDS = 60
# Installing the APK takes about 40 s in CI.
ADB_INSTALL_TIMEOUT_SECONDS = 90
MAX_HUNG_INSTALLS = 2
BOOT_TEST_COMPLETED = "Simple boot test completed"
BOOT_TEST_FAILED = "Simple boot test failed"
# QGC logs what failed its boot test, like the findings of its GStreamer and USB serial self-tests,
# before the marker.
GSTREAMER_SELF_TEST_CATEGORY = "Video.GStreamer.SelfTest"
SERIAL_SELF_TEST_CATEGORY = "Android.AndroidSerial.SelfTest"
_BOOT_TEST_REPORT_PATTERN = re.compile(
    rf"{re.escape(BOOT_TEST_FAILED)}|{re.escape(GSTREAMER_SELF_TEST_CATEGORY)}"
    rf"|{re.escape(SERIAL_SELF_TEST_CATEGORY)}"
)
MAX_BOOT_TEST_REPORT_LINES = 20
# After main() returns, Android destroys QGC's activity and Qt ends the process (exit-time teardown).
EXIT_TIMEOUT_SECONDS = 30
EXIT_CRASH_MESSAGE = "QGroundControl crashed after completing the boot test"
# What a crashing process logs itself: libc's abort and fatal-signal reports, ART's uncaught exceptions.
_APP_CRASH_PATTERN = re.compile(r"Fatal signal|FORTIFY:|FATAL EXCEPTION")
MAX_CRASH_REPORT_LINES = 10


def run_command(
    cmd: list[str], check: bool = False, timeout: float = ADB_COMMAND_TIMEOUT_SECONDS
) -> subprocess.CompletedProcess[bytes]:
    """Bytes-mode adb wrapper — logcat can contain non-UTF8 on native crashes."""
    result = run_bytes(cmd, timeout=timeout)
    if check and result.returncode != 0:
        stdout = output_text(result.stdout)
        stderr = output_text(result.stderr)
        raise RuntimeError(
            f"Command failed ({result.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{stdout}\n"
            f"stderr:\n{stderr}"
        )
    return result


def adb_timeout_message(error: subprocess.TimeoutExpired) -> str:
    return f"adb did not respond within {error.timeout:g}s: {' '.join(error.cmd)}"


def adb_ready() -> bool:
    """Report whether adb sees the device and it has finished booting; a hung probe is not ready."""
    try:
        state = run_command(["adb", "get-state"], timeout=ADB_PROBE_TIMEOUT_SECONDS)
        if state.returncode != 0 or output_text(state.stdout).strip() != "device":
            return False
        boot_completed = run_command(
            ["adb", "shell", "getprop", "sys.boot_completed"], timeout=ADB_PROBE_TIMEOUT_SECONDS
        )
    except subprocess.TimeoutExpired:
        return False
    return boot_completed.returncode == 0 and output_text(boot_completed.stdout).strip() == "1"


def wait_for_adb_ready(timeout: int) -> bool:
    """Start the adb server if needed, then poll until the device is ready or timeout passes."""
    try:
        run_command(["adb", "start-server"], timeout=ADB_PROBE_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        gh_warning(f"adb start-server timed out after {ADB_PROBE_TIMEOUT_SECONDS}s")
    try:
        return wait_until(adb_ready, timeout=timeout, interval=2, description="emulator boot")
    except TimeoutError:
        return False


def install_with_retries(apk_path: Path, retries: int, retry_delay: int) -> bool:
    hung = 0
    for attempt in range(1, retries + 1):
        try:
            result = run_command(
                ["adb", "install", "-r", str(apk_path)], timeout=ADB_INSTALL_TIMEOUT_SECONDS
            )
        except subprocess.TimeoutExpired as error:
            detail = adb_timeout_message(error)
            hung += 1
        else:
            if result.returncode == 0:
                return True
            stdout = output_text(result.stdout).strip()
            stderr = output_text(result.stderr).strip()
            detail = f"stdout={stdout!r} stderr={stderr!r}"
        gh_warning(f"adb install attempt {attempt}/{retries} failed. {detail}")
        if hung == MAX_HUNG_INSTALLS:
            return False
        if attempt < retries:
            time.sleep(retry_delay)
    return False


def grant_all_files_access(package_name: str) -> None:
    """Grant the app all-files access before it starts.

    QGC otherwise requests it at startup by opening the system settings over its window, which
    then never gets a surface, so the boot test does not complete.
    """
    cmd = ["adb", "shell", "appops", "set", "--uid", package_name]
    try:
        result = run_command(
            [*cmd, "MANAGE_EXTERNAL_STORAGE", "allow"], timeout=ADB_PROBE_TIMEOUT_SECONDS
        )
    except subprocess.TimeoutExpired:
        gh_warning(f"Granting {package_name} all-files access timed out")
        return
    if result.returncode != 0:
        detail = output_text(result.stderr).strip() or output_text(result.stdout).strip()
        gh_warning(f"Cannot grant {package_name} all-files access: {detail}")


def read_logcat() -> str:
    try:
        result = run_command(["adb", "logcat", "-d"], timeout=LOGCAT_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        gh_warning(f"adb logcat timed out after {LOGCAT_TIMEOUT_SECONDS}s")
        return ""
    if result.returncode != 0:
        return ""
    return output_text(result.stdout)


def write_log(path: Path, content: str) -> None:
    path.write_text(content, encoding="utf-8")


def print_log_group(content: str, pattern: re.Pattern[str], max_lines: int = 80) -> None:
    matches = [line for line in content.splitlines() if pattern.search(line)]
    with gh_group("Application logcat"):
        for line in matches[-max_lines:]:
            print(line)


_GSTREAMER_LOG_PATTERN = re.compile(
    r"gst|GStreamer|gstreamer|gst_init|gst_plugin|GST_PLUGIN|libgst|"
    r"GstVideoReceiver|videostreaming|qgcvideosinkbin",
    re.IGNORECASE,
)

_GSTREAMER_FAILURE_PATTERN = re.compile(r"Failed to initialize GStreamer", re.IGNORECASE)


def boot_test_report(content: str) -> list[str]:
    """Return the last logcat lines of a failed boot test and of QGC's self-tests."""
    lines = [line for line in content.splitlines() if _BOOT_TEST_REPORT_PATTERN.search(line)]
    return lines[-MAX_BOOT_TEST_REPORT_LINES:]


def print_gstreamer_log_group(content: str, max_lines: int = 120) -> None:
    matches = [line for line in content.splitlines() if _GSTREAMER_LOG_PATTERN.search(line)]
    if not matches:
        gh_notice("No GStreamer-related logcat lines found")
        return
    with gh_group(f"GStreamer logcat ({len(matches)} lines)"):
        for line in matches[-max_lines:]:
            print(line)


_LOGCAT_TIME_PATTERN = re.compile(r"^(?P<timestamp>\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3})")
# LogcatPoller's `-v time` format: "MM-DD HH:MM:SS.mmm L/Tag( PID): message".
_LOGCAT_PID_PATTERN = re.compile(
    r"^\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d{3} [VDIWEFS]/[^(]*\(\s*(?P<pid>\d+)\):"
)


def _extract_logcat_timestamp(line: str) -> str | None:
    match = _LOGCAT_TIME_PATTERN.match(line)
    if not match:
        return None
    return match.group("timestamp")


def _logcat_overlap_start(timestamp: str) -> str:
    """Return the logcat time LOGCAT_OVERLAP before *timestamp*."""
    # Logcat prints no year; a leap year accepts every date.
    start = datetime.strptime(f"2000-{timestamp}", "%Y-%m-%d %H:%M:%S.%f") - LOGCAT_OVERLAP
    return start.strftime("%m-%d %H:%M:%S.%f")[:-3]


def logcat_pid(line: str) -> int | None:
    match = _LOGCAT_PID_PATTERN.match(line)
    return int(match.group("pid")) if match else None


def boot_test_pid(content: str) -> int | None:
    """Return the pid of the process that logged the boot test's completion marker."""
    for line in content.splitlines():
        if BOOT_TEST_COMPLETED in line:
            return logcat_pid(line)
    return None


def crash_lines(content: str, pid: int) -> list[str]:
    """Return the lines reporting a crash of process *pid*: its own and crash_dump's."""
    dump_pattern = re.compile(rf"performing dump of process {pid}\b|\bpid: {pid}, tid: ")
    return [
        line
        for line in content.splitlines()
        if (logcat_pid(line) == pid and _APP_CRASH_PATTERN.search(line))
        or dump_pattern.search(line)
    ]


class LogcatPoller:
    """Incrementally poll logcat output to avoid re-reading full buffers."""

    def __init__(self) -> None:
        self._last_timestamp = ""
        self._seen_lines: set[str] = set()
        self._all_lines: list[str] = []

    def poll(self) -> tuple[str, str]:
        cmd = ["adb", "logcat", "-d", "-v", "time"]
        if self._last_timestamp:
            cmd.extend(["-T", _logcat_overlap_start(self._last_timestamp)])

        result = run_command(cmd)
        if result.returncode != 0:
            return "\n".join(self._all_lines), ""

        new_lines: list[str] = []
        for line in output_text(result.stdout).splitlines():
            if line in self._seen_lines:
                continue
            self._seen_lines.add(line)
            new_lines.append(line)
            self._last_timestamp = max(self._last_timestamp, _extract_logcat_timestamp(line) or "")

        self._all_lines.extend(new_lines)
        return "\n".join(self._all_lines), "\n".join(new_lines)


def get_process_table() -> str:
    result = run_command(["adb", "shell", "ps", "-A"])
    if result.returncode != 0:
        return ""
    return output_text(result.stdout)


def app_running_from_process_table(package_name: str, process_table: str) -> bool:
    package_prefix = f"{package_name}:"
    for line in process_table.splitlines():
        fields = line.split()
        if any(f == package_name or f.startswith(package_prefix) for f in fields):
            return True
    return False


def pid_in_process_table(pid: int, process_table: str) -> bool:
    """Report whether `ps -A` output, whose second column is the PID, lists *pid*."""
    return any(line.split()[1:2] == [str(pid)] for line in process_table.splitlines())


def watch_app_exit(logcat_content: str, timeout: int) -> tuple[list[str], str]:
    """Read logcat until the boot-tested process exits, for at most *timeout* seconds.

    Returns the lines reporting a crash of that process and the attempt's logcat. A process that
    is still running at the end only warns, and so does an adb that stops responding: the boot
    test has already passed.
    """
    pid = boot_test_pid(logcat_content)
    if pid is None:
        gh_warning(f"No pid on the '{BOOT_TEST_COMPLETED}' logcat line; not watching the app exit")
        return [], logcat_content

    print(f"Watching QGroundControl (pid {pid}) exit (timeout: {timeout}s)...")
    poller = LogcatPoller()
    content = ""
    try:
        for _ in range(timeout):
            running = pid_in_process_table(pid, get_process_table())
            content, delta = poller.poll()
            crashes = crash_lines(delta, pid)
            if crashes or not running:
                if not crashes:
                    # Let logd take what the process and crash_dump logged as it ended.
                    time.sleep(1)
                    content, delta = poller.poll()
                    crashes = crash_lines(delta, pid)
                return crashes, content or logcat_content
            time.sleep(1)
    except subprocess.TimeoutExpired as error:
        gh_warning(f"Stopped watching QGroundControl exit: {adb_timeout_message(error)}")
        return [], content or logcat_content

    gh_warning(f"QGroundControl (pid {pid}) was still running {timeout}s after the boot test")
    return [], content or logcat_content


def emit_failure(
    message: str,
    log_output: Path,
    log_pattern: re.Pattern[str],
    notice: str | None = None,
) -> int:
    gh_error(message)
    if notice:
        gh_notice(notice)
    logcat_content = read_logcat()
    write_log(log_output, logcat_content)
    print_log_group(logcat_content, log_pattern)
    print_gstreamer_log_group(logcat_content)
    return 1


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Run Android emulator boot smoke test for QGroundControl."
    )
    parser.add_argument("--apk", required=True, type=Path, help="Path to APK file")
    parser.add_argument(
        "--package",
        default="org.mavlink.qgroundcontrol",
        help="Android package name",
    )
    parser.add_argument("--timeout", type=int, default=120, help="Timeout in seconds")
    parser.add_argument(
        "--log-output",
        type=Path,
        default=Path(env_default("RUNNER_TEMP") or tempfile.gettempdir()) / "qgc_emulator_boot.log",
        help="Path to store full logcat output (default: $RUNNER_TEMP/qgc_emulator_boot.log)",
    )
    parser.add_argument(
        "--adb-ready-timeout",
        type=int,
        default=ADB_READY_TIMEOUT_SECONDS,
        help="Timeout in seconds for adb device and boot readiness",
    )
    parser.add_argument(
        "--install-retries",
        type=int,
        default=4,
        help="Number of retries for adb install",
    )
    parser.add_argument(
        "--install-retry-delay",
        type=int,
        default=5,
        help="Delay in seconds between adb install retries",
    )
    parser.add_argument(
        "--launch-retries",
        type=int,
        default=2,
        help="Number of launch attempts before failing the boot test",
    )
    parser.add_argument(
        "--exit-timeout",
        type=int,
        default=EXIT_TIMEOUT_SECONDS,
        help="Seconds to watch the app exit after the boot test completes",
    )
    return parser.parse_args(argv)


def run_boot_attempt(
    package_name: str,
    timeout: int,
    app_launch_pattern: re.Pattern[str],
    app_log_pattern: re.Pattern[str],
    crash_signature_pattern: re.Pattern[str],
    crash_context_pattern: re.Pattern[str],
    crash_log_pattern: re.Pattern[str],
) -> tuple[bool, str | None, str | None, str, re.Pattern[str]]:
    run_command(["adb", "shell", "am", "force-stop", package_name])
    run_command(["adb", "logcat", "-c"])
    logcat_poller = LogcatPoller()

    launch_result = run_command(
        [
            "adb",
            "shell",
            "monkey",
            "-p",
            package_name,
            "-c",
            "android.intent.category.LAUNCHER",
            "1",
        ]
    )
    if launch_result.returncode != 0:
        return (
            False,
            f"Failed to launch app via monkey (exit code {launch_result.returncode})",
            None,
            read_logcat(),
            app_log_pattern,
        )

    print(f"Waiting for boot test to complete (timeout: {timeout}s)...")
    app_launched = False
    app_seen_running_once = False
    consecutive_not_running = 0

    for second in range(1, timeout + 1):
        logcat_content, logcat_delta = logcat_poller.poll()
        saw_app_logs = bool(app_log_pattern.search(logcat_delta))

        if BOOT_TEST_FAILED in logcat_delta:
            return (
                False,
                "QGroundControl's simple boot test failed",
                None,
                logcat_content,
                app_log_pattern,
            )
        if BOOT_TEST_COMPLETED in logcat_delta:
            print(f"Boot test completed successfully in {second}s")
            return True, None, None, logcat_content, app_log_pattern

        process_table = get_process_table()
        is_running = app_running_from_process_table(package_name, process_table)
        if is_running:
            app_seen_running_once = True
            consecutive_not_running = 0

        launch_detected_in_log = bool(app_launch_pattern.search(logcat_delta))
        if not app_launched and (launch_detected_in_log or is_running or saw_app_logs):
            app_launched = True
            if launch_detected_in_log:
                launch_source = "logcat marker"
            elif is_running:
                launch_source = "running process"
            else:
                launch_source = "application logs"
            print(f"App launch detected ({launch_source}); waiting for '{BOOT_TEST_COMPLETED}'.")

        has_relevant_crash = any(
            crash_signature_pattern.search(line) and crash_context_pattern.search(line)
            for line in logcat_delta.splitlines()
        )
        if has_relevant_crash:
            return (
                False,
                "Crash detected during boot test",
                None,
                logcat_content,
                crash_log_pattern,
            )

        gstreamer_failure = next(
            (line for line in logcat_delta.splitlines() if _GSTREAMER_FAILURE_PATTERN.search(line)),
            None,
        )
        if gstreamer_failure:
            return (
                False,
                "GStreamer initialization failed during boot test",
                gstreamer_failure,
                logcat_content,
                app_log_pattern,
            )

        if app_launched:
            if app_seen_running_once and not is_running:
                consecutive_not_running += 1
            if app_seen_running_once and consecutive_not_running >= 5:
                return (
                    False,
                    f"App process exited before logging '{BOOT_TEST_COMPLETED}'",
                    None,
                    logcat_content,
                    crash_log_pattern,
                )

        if second == timeout:
            message = f"Boot test timed out after {timeout}s"
            notice = None
            if is_running:
                message = (
                    f"QGroundControl is running but did not log '{BOOT_TEST_COMPLETED}' "
                    f"within {timeout}s"
                )
                notice = (
                    "The APK must launch QGroundControl with --simple-boot-test --logging:Main "
                    "(configure it with -C .github/actions/android-emulator-test/boot-test.cmake)."
                )
            elif app_launched:
                message = f"App launched but did not log '{BOOT_TEST_COMPLETED}' within {timeout}s"
            return (False, message, notice, logcat_content, app_log_pattern)

        time.sleep(1)

    return (
        False,
        "Boot test did not reach a passing condition",
        None,
        read_logcat(),
        app_log_pattern,
    )


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)

    package_escaped = re.escape(args.package)
    app_launch_pattern = re.compile(
        rf"(ActivityTaskManager|ActivityManager): (Displayed|Start proc).+{package_escaped}",
        re.IGNORECASE,
    )
    crash_signature_pattern = re.compile(
        r"FATAL EXCEPTION|Fatal signal|UnsatisfiedLinkError|dlopen failed",
        re.IGNORECASE,
    )
    crash_context_pattern = re.compile(
        rf"{package_escaped}|org\.qtproject|qtMainLoopThread|QGroundControl",
        re.IGNORECASE,
    )
    app_log_pattern = re.compile(
        rf"{package_escaped}|QGroundControl|qtMainLoopThread|org\.qtproject|qt\.qml|SDL|GStreamer|GstVideoReceiver",
        re.IGNORECASE,
    )
    crash_log_pattern = re.compile(
        rf"{package_escaped}|QGroundControl|qtMainLoopThread|org\.qtproject|qt\.qml|SDL|FATAL|Fatal|dlopen",
        re.IGNORECASE,
    )

    print(
        "Waiting for emulator boot completion "
        f"(timeout: {args.adb_ready_timeout}s) before install..."
    )
    if not wait_for_adb_ready(args.adb_ready_timeout):
        return emit_failure(
            f"Emulator did not reach ready state within {args.adb_ready_timeout}s",
            args.log_output,
            app_log_pattern,
        )

    if not install_with_retries(args.apk, args.install_retries, args.install_retry_delay):
        return emit_failure(
            "adb install failed",
            args.log_output,
            app_log_pattern,
        )
    grant_all_files_access(args.package)

    final_error_message = "Boot test did not reach a passing condition"
    final_notice = None
    final_logcat = ""
    final_log_pattern = app_log_pattern
    earlier_logs = ""

    for attempt in range(1, args.launch_retries + 1):
        print(f"Starting boot test attempt {attempt}/{args.launch_retries}...")
        adb_hung = False
        try:
            passed, message, notice, logcat_content, log_pattern = run_boot_attempt(
                package_name=args.package,
                timeout=args.timeout,
                app_launch_pattern=app_launch_pattern,
                app_log_pattern=app_log_pattern,
                crash_signature_pattern=crash_signature_pattern,
                crash_context_pattern=crash_context_pattern,
                crash_log_pattern=crash_log_pattern,
            )
        except subprocess.TimeoutExpired as error:
            passed, message, notice = False, adb_timeout_message(error), None
            logcat_content, log_pattern = "", app_log_pattern
            adb_hung = True

        if passed:
            # A crash at exit is QGC's, not the emulator's, so a new attempt must not hide it.
            crashes, logcat_content = watch_app_exit(logcat_content, args.exit_timeout)
            write_log(args.log_output, earlier_logs + logcat_content)
            if crashes:
                gh_error("\n".join([EXIT_CRASH_MESSAGE, *crashes[:MAX_CRASH_REPORT_LINES]]))
                print_log_group(logcat_content, crash_log_pattern)
                return 1
            print_log_group(logcat_content, app_log_pattern)
            print_gstreamer_log_group(logcat_content)
            print(f"Emulator boot test passed for {args.package}")
            return 0

        if message:
            final_error_message = message
        final_notice = notice
        final_logcat = logcat_content
        final_log_pattern = log_pattern

        if attempt < args.launch_retries:
            gh_warning(
                f"{final_error_message} on attempt {attempt}/{args.launch_retries}; retrying..."
            )
            # The next attempt clears logcat. A hung adb would only use up the step's time.
            attempt_log = logcat_content if adb_hung else read_logcat() or logcat_content
            earlier_logs += f"{attempt_log}\n===== Attempt {attempt + 1} =====\n"
            time.sleep(2)

    if not final_logcat:
        final_logcat = read_logcat()

    write_log(args.log_output, earlier_logs + final_logcat)
    gh_error("\n".join([final_error_message, *boot_test_report(final_logcat)]))
    if final_notice:
        gh_notice(final_notice)
    print_log_group(final_logcat, final_log_pattern)
    print_gstreamer_log_group(final_logcat)
    return 1


if __name__ == "__main__":
    sys.exit(main())
