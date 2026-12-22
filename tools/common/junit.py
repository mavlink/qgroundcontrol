"""CTest JUnit XML parsing: test cases, outcomes, durations, failure excerpts, and skipped functions."""

from __future__ import annotations

import re
from dataclasses import dataclass
from typing import TYPE_CHECKING

from .format import clip
from .xml import xml_parse

if TYPE_CHECKING:
    from os import PathLike
    from xml.etree.ElementTree import Element

__all__ = ["JUnitCase", "failure_excerpt", "parse_junit"]

# First line of a QtTest, sanitizer, or fatal-message failure; indented lines that follow it
# (Actual/Expected/Loc, stack frames) belong to it.
_FAILURE_START = re.compile(
    r"^(?:FAIL!|XPASS|QFATAL|QCRITICAL)\s*:|(?:ERROR|SUMMARY): \w*Sanitizer|runtime error:"
    r"|^Received signal \d|^A crash occurred in|^\s+\w+ function time: \d+ms, total time:"
)
# The stack Qt Test prints after a crash: every thread's from gdb or lldb (Linux, macOS), or its own list
# of the crashed thread's symbols (Windows).
_STACK_START = re.compile(r"^(?:=== Stack trace ===|Stack:)$")
# CTest cuts long output in the middle
_STACK_END = re.compile(
    r"^(?:=== End of stack trace ===|\[This part of the test output was removed .*)$"
)
_THREAD = re.compile(r"^\W*thread #?(?P<number>\d+)\b", re.IGNORECASE)
_STACK_FRAMES = (
    re.compile(r"^#\d+\s+(?:0x[0-9a-f]+ in )?(?P<name>.+?) \(.*\) at (?P<at>\S+)$"),
    re.compile(
        r"^\W*frame #\d+: 0x[0-9a-f]+ [^`]+`(?P<name>.+?)(?:\(.*\))?(?: \+ \d+)?(?: at (?P<at>\S+))?$"
    ),
    re.compile(r"^#\s*\d+: (?P<name>.+)\(\) - 0x"),
)
# The frames above the code that crashed: the signal's delivery, then how a fatal message ends the process
# macOS's sample tool lists each thread's calls from the outermost to the innermost, indented by depth
_SAMPLED_THREAD = re.compile(r"^ +\d+ Thread_\d+")
_SAMPLED_FRAME = re.compile(
    r"^(?P<indent>[ +!:|]+)\d+ (?P<name>.+?)(?:\(.*\).*)?  \(in [^)]+\)(?:.*\]  (?P<at>\S+:\d+))?"
)
_SIGNAL_FRAME = re.compile(r"^(?:<signal handler called>|_sigtramp)$")
_ABORT_FRAME = re.compile(
    r"^(?:__|raise$|abort$|gsignal$|pthread_kill$|system$|qAbort|qt_|qFatal|QMessageLogger::|QTestLog::|"
    r"printFatalStack|testCaptureHandler|QTest::CrashHandler::)"
)
# Qt's signal and test function calls
_CALL_FRAME = re.compile(
    r"^(?:QMetaMethod|QMetaObject::|QtPrivate::|void doActivate|doActivate)|::qt_static_metacall$"
)
# What called the test function, unlike the waits it calls
_TEST_LIBRARY_FRAME = re.compile(r"^QTest::(?!qWait|qSleep)")
_STACK_MAX_FRAMES = 12
_SKIPPED_FUNCTION = re.compile(r"^SKIP\s*: \w+::(?P<text>.+)$", re.MULTILINE)
_SKIPPED_TOTAL = re.compile(r"^Totals: .* (\d+) skipped, \d+ blacklisted", re.MULTILINE)
# CTest's failure message when a test only exited non-zero; the output says more.
_GENERIC_FAILURE_MESSAGES = {"", "failed"}
_EXCERPT_MAX_LINES = 12


@dataclass(frozen=True)
class JUnitCase:
    name: str
    suite: str
    outcome: str
    seconds: float
    excerpt: tuple[str, ...] = ()
    # Test functions the test skipped, and the "function() reason" of those its output still has
    skipped_functions: int = 0
    skip_reasons: tuple[str, ...] = ()


def _case_outcome(case: Element) -> str:
    if case.find("failure") is not None or case.find("error") is not None:
        return "failed"
    if case.get("status") == "fail":
        return "failed"
    if case.find("skipped") is not None or case.get("status") in {"notrun", "disabled"}:
        return "skipped"
    return "passed"


def _sampled_main_stack(lines: list[str]) -> list[tuple[str, str]]:
    """Return the frames of the first thread, the main one, in the output of macOS's sample tool."""
    start = next((i for i, line in enumerate(lines) if _SAMPLED_THREAD.match(line)), len(lines))
    frames: list[tuple[str, str]] = []
    depth = 0
    for line in lines[start + 1 :]:
        found = _SAMPLED_FRAME.match(line)
        # A line no deeper than the last one is another path the thread took while it was sampled, or another thread
        if found is None or len(found["indent"]) <= depth:
            break
        depth = len(found["indent"])
        frames.append((found["name"], found["at"] or ""))
    return frames[::-1]


def _crash_stack(lines: list[str]) -> list[str]:
    """Return the top frames of the crashed thread's stack, when the test printed one.

    Without a crash, as in a function that ran into Qt Test's time limit, it is the main thread's.
    """
    start = next((i for i, line in enumerate(lines) if _STACK_START.match(line.strip())), None)
    if start is None:
        return []
    threads: list[list[tuple[str, str]]] = [[]]
    main = 0
    for line in lines[start + 1 :]:
        # The abort after a time limit prints a second trace, whose crashed thread is Qt Test's own
        if _STACK_END.match(line.strip()):
            break
        if thread := _THREAD.match(line):
            if thread["number"] == "1":
                main = len(threads)
            threads.append([])
        elif found := next(
            (m for frame in _STACK_FRAMES if (m := frame.match(line.rstrip()))), None
        ):
            threads[-1].append((found["name"], found.groupdict().get("at") or ""))
    # What is above the signal's delivery is Qt Test's handler
    signals = [[bool(_SIGNAL_FRAME.match(name)) for name, _ in stack] for stack in threads]
    crashed = next((i for i, found in enumerate(signals) if any(found)), main)
    top = signals[crashed].index(True) + 1 if any(signals[crashed]) else 0
    stack = threads[crashed][top:] or _sampled_main_stack(lines[start + 1 :])
    frames: list[str] = []
    for name, at in stack:
        if name == "???" or _CALL_FRAME.search(name) or (not frames and _ABORT_FRAME.match(name)):
            continue
        if _TEST_LIBRARY_FRAME.match(name) or len(frames) == _STACK_MAX_FRAMES:
            break
        frames.append(f"   {name}{f' at {at}' if at else ''}")
    return ["Stack:", *frames] if frames else []


def failure_excerpt(message: str, output: str) -> tuple[str, ...]:
    """Return the lines that explain a test failure: its failure reports, else the output tail.

    A crash adds the top of its stack.
    """
    lines = output.splitlines()
    picked: list[str] = []
    index = 0
    while index < len(lines) and len(picked) < _EXCERPT_MAX_LINES:
        if not _FAILURE_START.search(lines[index]):
            index += 1
            continue
        picked.append(lines[index].rstrip())
        index += 1
        while (
            index < len(lines)
            and lines[index][:1].isspace()
            and lines[index].strip()
            and len(picked) < _EXCERPT_MAX_LINES
        ):
            picked.append(lines[index].rstrip())
            index += 1
    if picked:
        return (*picked, *_crash_stack(lines))
    tail = [line.rstrip() for line in lines if line.strip()][-6:]
    head = [] if message.strip().lower() in _GENERIC_FAILURE_MESSAGES else [message.strip()]
    return tuple(head + tail)


def parse_junit(path: str | PathLike[str], suite: str = "") -> tuple[list[JUnitCase], float | None]:
    """Return the test cases of a CTest JUnit file and its wall time (the testsuite's time).

    Test names are clipped (``common.format.clip``) because they come from pull request code.
    Raises ``OSError`` or ``common.xml.XMLParseError`` for an unreadable report.
    """
    root = xml_parse(path).getroot()
    if root is None:
        return [], None
    cases: list[JUnitCase] = []
    for case in root.iter("testcase"):
        outcome = _case_outcome(case)
        output = case.findtext("system-out") or ""
        excerpt: tuple[str, ...] = ()
        if outcome == "failed":
            failure = case.find("failure")
            if failure is None:
                failure = case.find("error")
            message = failure.get("message", "") if failure is not None else ""
            excerpt = failure_excerpt(message, output)
        try:
            seconds = float(case.get("time", "0"))
        except ValueError:
            seconds = 0.0
        name = clip(case.get("name") or case.get("classname") or "<unnamed>")
        reasons = tuple(clip(found["text"]) for found in _SKIPPED_FUNCTION.finditer(output))
        skipped = max(sum(int(n) for n in _SKIPPED_TOTAL.findall(output)), len(reasons))
        cases.append(JUnitCase(name, suite, outcome, seconds, excerpt, skipped, reasons))
    try:
        wall = float(root.get("time", "")) if root.tag == "testsuite" else None
    except ValueError:
        wall = None
    return cases, wall
