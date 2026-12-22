"""Tests for tools/common/junit.py."""

from __future__ import annotations

from typing import TYPE_CHECKING
from xml.sax.saxutils import escape, quoteattr

import pytest
from common.junit import failure_excerpt, parse_junit
from common.xml import XMLParseError

if TYPE_CHECKING:
    from pathlib import Path

QT_FAILURE = """********* Start testing of MissionControllerTest *********
PASS   : MissionControllerTest::initTestCase()
FAIL!  : MissionControllerTest::_testGimbalRecalc() Compared values are not the same
   Actual   (visualItems->count()): 3
   Expected (4)                     : 4
   Loc: [src/MissionManager/MissionControllerTest.cc(412)]
PASS   : MissionControllerTest::cleanupTestCase()
Totals: 2 passed, 1 failed, 0 skipped, 0 blacklisted, 4120ms
"""
ASAN_FAILURE = """PASS   : VehicleLinkManagerTest::initTestCase()
==4242==ERROR: AddressSanitizer: heap-use-after-free on address 0x602000001234
    #0 0x55d1 in LinkInterface::_freeMavlinkChannel() src/Comms/LinkInterface.cc:88
    #1 0x55d2 in VehicleLinkManager::_removeLink() src/Vehicle/VehicleLinkManager.cc:201

SUMMARY: AddressSanitizer: heap-use-after-free src/Comms/LinkInterface.cc:88
"""
GDB_CRASH = """PASS   : ATest::initTestCase()
Received signal 11 (SIGSEGV), code SEGV_MAPERR, at instruction address 0x5e85, accessing address 0x8
         _test function time: 0ms, total time: 412ms

=== Stack trace ===
[New LWP 89226]
Thread 2 (Thread 0x707e (LWP 89226) "Worker"):
#0  0x00007c03 in Worker::run (this=0x5d3f) at ../src/Worker.cc:133

Thread 1 (Thread 0x707f (LWP 89220) "QGroundControl"):
#0  0x00007c03 in wait4 (pid=1) at ../sysdeps/wait4.c:30
#1  0x00007c04 in <signal handler called> () at /usr/lib/libc.so.6
#2  __GI_raise (sig=sig@entry=6) at ../sysdeps/posix/raise.c:26
#3  0x00007c05 in qAbort () at /home/qt/src/qassert.cpp:47
#4  0x00005d3e in (anonymous namespace)::load (path=...) at ../src/Vehicle.cc:112
#5  0x00005d3f in Vehicle::qt_static_metacall (_o=0x5d) at moc_Vehicle.cpp:9
#6  0x00005d40 in ATest::_test (this=0x5d3f) at ../test/ATest.cc:7
#7  0x00007c06 in QTest::qExec (testObject=0x7ffc) at /home/qt/src/qtestcase.cpp:2622
#8  0x00005d41 in main (argc=2) at ../src/main.cc:9

"""
LLDB_CRASH = """Received signal 6 (SIGABRT)

=== Stack trace ===
* thread #1, queue = 'com.apple.main-thread', stop reason = signal SIGSTOP
  * frame #0: 0x0000000181a libsystem_kernel.dylib`__wait4 + 8
    frame #1: 0x0000000181b libsystem_platform.dylib`_sigtramp + 56
    frame #2: 0x0000000181c libsystem_c.dylib`abort + 124
    frame #3: 0x0000000104d QGroundControl`Vehicle::load(this=0x6000, path=(d = 0x1)) at Vehicle.cc:112:5
  thread #2, name = 'Worker'
    frame #0: 0x0000000181d QGroundControl`Worker::run(this=0x6001) at Worker.cc:133:5
"""
WINDOWS_CRASH = """QFATAL : ATest::_test() ASSERT failure in clamp: "min <= max"
A crash occurred in C:\\QGroundControl.exe.
While testing _test

Stack:
#  1: QTest::CrashHandler::windowsFaultHandler() - 0x00007FF6
#  2: printFatalStack() - 0x00007FF7
#  3: testCaptureHandler() - 0x00007FF8
#  4: qt_message_output() - 0x00007FF9
#  5: QMessageLogger::fatal() - 0x00007FFA
#  6: Vehicle::load() - 0x00007FFB
#  7: Unable to obtain symbol

"""
GDB_FUNCTION_TIMEOUT = """PASS   : ATest::initTestCase()

         _test function time: 60000ms, total time: 60412ms

=== Stack trace ===
Thread 2 (Thread 0x707e (LWP 89226) "QtTest Watchdog"):
#0  0x00007c03 in wait4 (pid=1) at ../sysdeps/wait4.c:30

Thread 1 (Thread 0x707f (LWP 89220) "QGroundControl"):
#0  __syscall_cancel (nr=202) at ./nptl/cancellation.c:75
#1  0x00005d3e in Receiver::stop (this=0x5d3f) at ../src/Receiver.cc:75
#2  0x00005d40 in ATest::_test (this=0x5d3f) at ../test/ATest.cc:7
#3  0x00007c06 in QTest::qExec (testObject=0x7ffc) at /home/qt/src/qtestcase.cpp:2622
...
[This part of the test output was removed since it exceeds the threshold of 307200 bytes.]
...
Thread 2 (Thread 0x707e (LWP 89226) "QtTest Watchdog"):
#0  0x00007c04 in <signal handler called> () at /usr/lib/libc.so.6
#1  0x00007c05 in std::thread::run () at /usr/include/thread:5
=== End of stack trace ===
"""
MACOS_FUNCTION_TIMEOUT = """QFATAL : ATest::_test() Test function timed out
=== Stack trace ===
Call graph:
    10 Thread_79283   DispatchQueue_1: com.apple.main-thread  (serial)
    + 10 start  (in dyld) + 3240  [0x7ff802f561d8]
    +   10 QTest::qRun()  (in QtTest) + 2154  [0x119ca67aa]
    +     10 ???  (in QtTest)  load address 0x119c8b000 + 0x1870a  [0x119ca370a]
    +       10 ATest::qt_static_metacall(QObject*, int, void**)  (in QGroundControl) + 296  [0x10f]  moc_ATest.cpp:17
    +         10 ATest::_test()  (in QGroundControl) + 2252  [0x10fb6129c]  ATest.cc:7
    +           9 (anonymous namespace)::load(QString const&) const  (in QGroundControl) + 9  [0x10f]  Vehicle.cc:112
    +           ! 9 QTest::qWait(std::chrono::duration<long long, std::ratio<1l, 1000l>>)  (in QtCore) + 241  [0x11e]
    +           !   9 nanosleep  (in libsystem_c.dylib) + 199  [0x7ff8031db0d8]
    +           1 Vehicle::other()  (in QGroundControl) + 9  [0x10f]  Vehicle.cc:9
    10 Thread_79796: Worker
    + 10 Worker::run()  (in QGroundControl) + 15  [0x7ff80333781b]  Worker.cc:133

=== End of stack trace ===
"""
TIMEOUT_OUTPUT = """PASS   : FTPManagerTest::initTestCase()
QDEBUG : FTPManagerTest::_testLsList() Waiting for burst read
QDEBUG : FTPManagerTest::_testLsList() Waiting for burst read
"""


def junit_xml(cases: list[tuple[str, str, float, str, str]], wall: float) -> str:
    """CTest --output-junit XML; cases are (name, outcome, seconds, message, output)."""
    rows = []
    for name, outcome, seconds, message, output in cases:
        status = {"passed": "run", "failed": "fail", "skipped": "notrun"}[outcome]
        child = {
            "passed": "",
            "failed": f"<failure message={quoteattr(message)}/>",
            "skipped": '<skipped message="Disabled"/>',
        }[outcome]
        rows.append(
            f"<testcase name={quoteattr(name)} classname={quoteattr(name)} "
            f'time="{seconds}" status="{status}">'
            f"{child}<system-out>{escape(output)}</system-out></testcase>"
        )
    failures = sum(case[1] == "failed" for case in cases)
    return (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        f'<testsuite name="Linux-c++" tests="{len(cases)}" failures="{failures}" time="{wall}">\n'
        + "\n".join(rows)
        + "\n</testsuite>\n"
    )


def test_failure_excerpt_prefers_test_reports_over_output_tail() -> None:
    assert failure_excerpt("Failed", QT_FAILURE) == (
        "FAIL!  : MissionControllerTest::_testGimbalRecalc() Compared values are not the same",
        "   Actual   (visualItems->count()): 3",
        "   Expected (4)                     : 4",
        "   Loc: [src/MissionManager/MissionControllerTest.cc(412)]",
    )
    assert failure_excerpt("Failed", ASAN_FAILURE)[0].startswith("==4242==ERROR: AddressSanitizer")
    assert failure_excerpt("Failed", "a\n\nb\n") == ("a", "b")
    assert failure_excerpt("Timeout", "") == ("Timeout",)


@pytest.mark.parametrize(
    ("output", "first", "frames"),
    [
        (
            GDB_CRASH,
            "Received signal 11 (SIGSEGV)",
            [
                "   (anonymous namespace)::load at ../src/Vehicle.cc:112",
                "   ATest::_test at ../test/ATest.cc:7",
            ],
        ),
        (
            LLDB_CRASH,
            "Received signal 6 (SIGABRT)",
            ["   Vehicle::load at Vehicle.cc:112:5"],
        ),
        (WINDOWS_CRASH, "QFATAL : ATest::_test()", ["   Vehicle::load"]),
        (
            GDB_FUNCTION_TIMEOUT,
            "         _test function time: 60000ms",
            [
                "   Receiver::stop at ../src/Receiver.cc:75",
                "   ATest::_test at ../test/ATest.cc:7",
            ],
        ),
        (
            MACOS_FUNCTION_TIMEOUT,
            "QFATAL : ATest::_test() Test function timed out",
            [
                "   nanosleep",
                "   QTest::qWait",
                "   (anonymous namespace)::load at Vehicle.cc:112",
                "   ATest::_test at ATest.cc:7",
            ],
        ),
    ],
    ids=["gdb", "lldb", "windows", "function timeout", "macOS function timeout"],
)
def test_failure_excerpt_ends_with_the_stack_of_the_failed_thread(
    output: str, first: str, frames: list[str]
) -> None:
    excerpt = failure_excerpt("", output)
    assert excerpt[0].startswith(first)
    assert list(excerpt[excerpt.index("Stack:") + 1 :]) == frames


def test_parse_junit_clips_long_names_and_reads_errors(tmp_path: Path) -> None:
    path = tmp_path / "junit.xml"
    path.write_text(
        '<testsuites><testsuite><testcase name="{}" time="x">'
        '<error message="Crashed"/></testcase></testsuite></testsuites>'.format("T" * 200),
        encoding="utf-8",
    )
    cases, wall = parse_junit(path)
    assert len(cases[0].name) == 120
    assert cases[0].name.endswith("…")
    assert (cases[0].outcome, cases[0].seconds, cases[0].excerpt) == ("failed", 0.0, ("Crashed",))
    assert wall is None


def test_parse_junit_rejects_entity_declarations(tmp_path: Path) -> None:
    path = tmp_path / "junit.xml"
    path.write_text(
        '<!DOCTYPE t [<!ENTITY x "y">]><testsuite><testcase name="&x;"/></testsuite>',
        encoding="utf-8",
    )
    with pytest.raises(XMLParseError):
        parse_junit(path)
