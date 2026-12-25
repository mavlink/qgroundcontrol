"""Ninja log and Clang time-trace build-hotspot summaries."""

from __future__ import annotations

import re
import shutil
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Any

from common.format import format_count, format_duration, format_list
from common.io import read_json, write_json
from common.markdown import code_span, md_table
from common.proc import run_captured

if TYPE_CHECKING:
    from collections.abc import Iterable


@dataclass(frozen=True)
class BuildEdge:
    """One completed Ninja build edge from .ninja_log."""

    output: str
    start_ms: int
    end_ms: int
    mtime: int
    command_hash: str

    @property
    def duration_ms(self) -> int:
        return max(0, self.end_ms - self.start_ms)


@dataclass(frozen=True)
class RebuiltOutput:
    """Output rebuilt multiple times in the parsed Ninja log."""

    output: str
    count: int
    total_ms: int
    max_ms: int


@dataclass(frozen=True)
class NinjaSummary:
    """Aggregated Ninja log data."""

    edges: list[BuildEdge]
    slowest_edges: list[BuildEdge]
    generated_edges: list[BuildEdge]
    rebuilt_outputs: list[RebuiltOutput]
    # The files a slow output was compiled from, for CMake's unity units.
    unity_sources: dict[str, list[str]] = field(default_factory=dict)


@dataclass(frozen=True)
class TimeTrace:
    """Summary of one Clang -ftime-trace JSON file."""

    path: Path
    total_ms: float
    top_events: list[tuple[str, float]]
    unity_sources: list[str] = field(default_factory=list)


@dataclass
class Hotspot:
    """Compile time of one header, template, or function, summed over every file that pays it."""

    name: str
    total_ms: float = 0.0
    count: int = 0
    # Headers only: how often each file was the one that included it.
    included_by: Counter[str] = field(default_factory=Counter)

    def add(self, duration_us: float) -> None:
        self.total_ms += duration_us / 1000.0
        self.count += 1


HOTSPOT_TITLES = {
    "headers": "Expensive Headers",
    "templates": "Expensive Templates",
    "template_families": "Expensive Template Families",
    "functions": "Expensive Functions",
}


@dataclass
class TraceSummary:
    """Every time trace of a build, slowest first, and the costs summed across them."""

    traces: list[TimeTrace] = field(default_factory=list)
    frontend_ms: float = 0.0
    backend_ms: float = 0.0
    hotspots: dict[str, dict[str, Hotspot]] = field(
        default_factory=lambda: {kind: {} for kind in HOTSPOT_TITLES}
    )

    def hotspot(self, kind: str, name: str) -> Hotspot:
        return self.hotspots[kind].setdefault(name, Hotspot(name))

    def slowest(self, kind: str, limit: int) -> list[Hotspot]:
        return sorted(self.hotspots[kind].values(), key=lambda item: item.total_ms, reverse=True)[
            :limit
        ]


def read_unity_sources(artifact: Path) -> list[str]:
    """Name the files in the CMake unity unit that *artifact*, its object or time trace, came from."""
    if not artifact.name.startswith("unity_"):
        return []
    try:
        unit = artifact.with_suffix("").read_text(encoding="utf-8")
    except (OSError, ValueError):
        return []
    return [Path(name).name for name in re.findall(r'^#include "(.+)"$', unit, re.MULTILINE)]


def _unity_suffix(sources: list[str]) -> str:
    return f" ({format_list(sources)})" if sources else ""


def parse_ninja_log(path: Path) -> list[BuildEdge]:
    """Parse Ninja's tab-separated .ninja_log file."""
    edges: list[BuildEdge] = []
    if not path.exists():
        raise FileNotFoundError(f"Ninja log not found: {path}")

    for line_number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue

        parts = line.split("\t")
        if len(parts) < 5:
            raise ValueError(
                f"Malformed Ninja log line {line_number}: expected at least 5 tab-separated fields"
            )

        start, end, mtime, output, command_hash = parts[:5]
        try:
            edges.append(
                BuildEdge(
                    output=output,
                    start_ms=int(start),
                    end_ms=int(end),
                    mtime=int(mtime),
                    command_hash=command_hash,
                )
            )
        except ValueError as exc:
            raise ValueError(
                f"Malformed Ninja log line {line_number}: invalid numeric field"
            ) from exc

    return edges


def classify_output(output: str) -> str:
    """Classify a build output into a coarse build-hotspot category."""
    normalized = output.replace("\\", "/")
    lower = normalized.lower()
    name = Path(normalized).name

    if "qmlcache" in lower:
        return "qmlcache"
    if "qmltyperegistrations" in lower:
        return "qmltyperegistration"
    if "_autogen/" in lower or "mocs_compilation" in lower or name.startswith("moc_"):
        return "autogen/moc"
    if "/.qt/rcc/" in lower or "/.rcc/" in lower or name.startswith("qrc_"):
        return "rcc"
    if name.endswith((".o", ".obj")):
        return "compile"
    if (
        name.endswith((".a", ".lib", ".so", ".dylib", ".dll", ".exe"))
        or lower.startswith(("release/", "debug/", "relwithdebinfo/", "minsizerel/"))
        or "/release/" in lower
        or "/debug/" in lower
    ):
        return "link/archive"
    return "other"


def summarize_ninja_log(
    edges: list[BuildEdge], *, limit: int, build_dir: Path | None = None
) -> NinjaSummary:
    """Build a sorted summary from Ninja log edges; *build_dir* names the files in unity units."""
    # Ninja logs every output of a command, including absolute/relative aliases.
    # Count each execution once; otherwise large autogen rules dominate totals.
    commands: dict[tuple[int, int, str], BuildEdge] = {}
    for edge in edges:
        identity = (edge.start_ms, edge.end_ms, edge.command_hash)
        previous = commands.get(identity)
        if previous is None or len(edge.output) < len(previous.output):
            commands[identity] = edge
    edges = list(commands.values())
    slowest = sorted(edges, key=lambda edge: edge.duration_ms, reverse=True)[:limit]
    generated = [
        edge
        for edge in sorted(edges, key=lambda edge: edge.duration_ms, reverse=True)
        if classify_output(edge.output) in {"autogen/moc", "qmlcache", "qmltyperegistration", "rcc"}
    ][:limit]

    by_output: dict[str, list[BuildEdge]] = {}
    for edge in edges:
        by_output.setdefault(edge.output, []).append(edge)

    rebuilt = [
        RebuiltOutput(
            output=output,
            count=len(output_edges),
            total_ms=sum(edge.duration_ms for edge in output_edges),
            max_ms=max(edge.duration_ms for edge in output_edges),
        )
        for output, output_edges in by_output.items()
        if len(output_edges) > 1
    ]
    rebuilt.sort(key=lambda item: (item.count, item.total_ms), reverse=True)

    return NinjaSummary(
        edges=edges,
        slowest_edges=slowest,
        generated_edges=generated,
        rebuilt_outputs=rebuilt[:limit],
        unity_sources={
            edge.output: sources
            for edge in (*slowest, *generated)
            if build_dir and (sources := read_unity_sources(build_dir / edge.output))
        },
    )


def _read_trace_events(path: Path) -> list[dict[str, Any]]:
    """Return a Clang -ftime-trace file's timed events."""
    data = read_json(path)
    if not isinstance(data, dict):
        raise ValueError(f"Not a Clang time-trace file: {path}")
    events = data.get("traceEvents")
    if not isinstance(events, list):
        raise ValueError(f"Not a Clang time-trace file: {path}")

    complete_events: list[dict[str, Any]] = []
    # Newer Clang versions write each header as a begin and an end event, older ones as one event.
    begun: dict[tuple[Any, Any], list[dict[str, Any]]] = {}
    for event in events:
        phase = event.get("ph")
        key = (event.get("name"), event.get("id"))
        if phase == "X" and isinstance(event.get("dur"), int | float):
            complete_events.append(event)
        elif phase == "b":
            begun.setdefault(key, []).append(event)
        elif phase == "e" and begun.get(key):
            begin = begun[key].pop()
            complete_events.append({**begin, "ph": "X", "dur": event["ts"] - begin["ts"]})
    if not complete_events:
        raise ValueError(f"No complete time-trace events found: {path}")
    return complete_events


def parse_time_trace(path: Path, *, event_limit: int = 8) -> TimeTrace:
    """Parse one Clang -ftime-trace JSON file."""
    return _summarize_trace(path, _read_trace_events(path), event_limit=event_limit)


def _event_detail(event: dict[str, Any]) -> str:
    args = event.get("args")
    return str(args.get("detail") or "") if isinstance(args, dict) else ""


def _summarize_trace(
    path: Path, complete_events: list[dict[str, Any]], *, event_limit: int = 8
) -> TimeTrace:
    total_us = max(
        (
            event["dur"]
            for event in complete_events
            if event.get("name") in {"ExecuteCompiler", "Total ExecuteCompiler"}
        ),
        default=max(event["dur"] for event in complete_events),
    )

    detail_events: list[tuple[str, float]] = []
    for event in complete_events:
        name = str(event.get("name", "unknown"))
        if name in {"ExecuteCompiler", "Total ExecuteCompiler"} or name.startswith("Total "):
            continue
        detail = _event_detail(event)
        label = f"{name}: {detail}" if detail else name
        detail_events.append((label, event["dur"] / 1000.0))

    detail_events.sort(key=lambda item: item[1], reverse=True)
    return TimeTrace(
        path=path,
        total_ms=total_us / 1000.0,
        top_events=detail_events[:event_limit],
        unity_sources=read_unity_sources(path),
    )


def template_family(name: str) -> str:
    """Replace a template's arguments, so that every instantiation has the same name."""
    family: list[str] = []
    depth = 0
    for char in name:
        if char == "<":
            if depth == 0:
                family.append("<$>")
            depth += 1
        elif char == ">" and depth:
            depth -= 1
        elif depth == 0:
            family.append(char)
    return "".join(family)


def _add_headers(summary: TraceSummary, events: list[dict[str, Any]]) -> None:
    enclosing: list[tuple[float, str]] = []
    for event in sorted(events, key=lambda event: (event.get("ts", 0), -event["dur"])):
        name, start = _event_detail(event), event.get("ts", 0)
        while enclosing and enclosing[-1][0] <= start:
            enclosing.pop()
        # A header that includes itself indirectly is already counted by its outer event.
        if all(name != outer for _end, outer in enclosing):
            header = summary.hotspot("headers", name)
            header.add(event["dur"])
            if enclosing:
                header.included_by[enclosing[-1][1]] += 1
        enclosing.append((start + event["dur"], name))


def _add_hotspots(summary: TraceSummary, events: list[dict[str, Any]]) -> None:
    for event in events:
        name, duration = event.get("name"), event["dur"]
        if name == "Frontend":
            summary.frontend_ms += duration / 1000.0
        elif name == "Backend":
            summary.backend_ms += duration / 1000.0
        elif name in {"InstantiateClass", "InstantiateFunction"}:
            template = _event_detail(event)
            summary.hotspot("templates", template).add(duration)
            summary.hotspot("template_families", template_family(template)).add(duration)
        elif name == "OptFunction":
            summary.hotspot("functions", _event_detail(event)).add(duration)
    _add_headers(summary, [event for event in events if event.get("name") == "Source"])


def find_time_traces(root: Path) -> TraceSummary:
    """Find, parse, and sum up Clang time-trace JSON files below *root*."""
    summary = TraceSummary()
    if not root.exists():
        return summary

    for path in root.rglob("*.json"):
        try:
            events = _read_trace_events(path)
        except (OSError, ValueError):
            continue
        summary.traces.append(_summarize_trace(path, events))
        _add_hotspots(summary, events)

    summary.traces.sort(key=lambda trace: trace.total_ms, reverse=True)
    return summary


def demangle(names: Iterable[str]) -> dict[str, str]:
    """Map C++ symbols to readable names; without a demangler, each maps to itself."""
    symbols = list(names)
    tool = shutil.which("c++filt") or shutil.which("llvm-cxxfilt")
    if tool and symbols:
        # -n: Clang's traces never add the underscore that macOS object files put before a symbol.
        result = run_captured([tool, "-n", *symbols], timeout=30)
        readable = result.stdout.splitlines()
        if result.returncode == 0 and len(readable) == len(symbols):
            return dict(zip(symbols, readable, strict=True))
    return {symbol: symbol for symbol in symbols}


def format_ms(duration_ms: int | float) -> str:
    """Format milliseconds as seconds with compact precision."""
    return f"{duration_ms / 1000.0:.2f}s"


def build_report(summary: NinjaSummary, trace_summary: TraceSummary, *, limit: int) -> str:
    """Build a Markdown-style text report."""
    lines: list[str] = [
        "# Build Profile Report",
        "",
        f"Parsed Ninja edges: {len(summary.edges)}",
        "",
    ]

    lines.extend(_edge_section("Slowest Ninja Edges", summary.slowest_edges, summary))
    lines.extend(_edge_section("Generated Step Hotspots", summary.generated_edges, summary))
    links = sorted(
        (edge for edge in summary.edges if classify_output(edge.output) == "link/archive"),
        key=lambda edge: edge.duration_ms,
        reverse=True,
    )
    lines.extend(_edge_section("Link and Archive Hotspots", links[:limit], summary))
    lines.extend(
        [
            "## Task Time by Category",
            "",
            "Task durations overlap; these totals are not wall time.",
            "",
        ]
    )
    for category, values in category_totals(summary.edges).items():
        lines.append(
            f"- {category}: {values['count']} commands, {format_ms(values['duration_ms'])}"
        )
    lines.append("")

    lines.extend(["## Most Rebuilt Outputs"])
    if summary.rebuilt_outputs:
        for item in summary.rebuilt_outputs[:limit]:
            lines.append(
                f"- {item.count}x, total {format_ms(item.total_ms)}, max {format_ms(item.max_ms)}: `{item.output}`"
            )
    else:
        lines.append("- No repeated outputs in the parsed Ninja log.")
    lines.append("")

    lines.extend(["## Slowest Time Traces"])
    if trace_summary.traces:
        for trace in trace_summary.traces[:limit]:
            files = _unity_suffix(trace.unity_sources)
            lines.append(f"- {format_ms(trace.total_ms)}: `{trace.path}`{files}")
            for label, duration_ms in trace.top_events[:3]:
                lines.append(f"  - {format_ms(duration_ms)}: {label}")
    else:
        lines.append("- No Clang time-trace JSON files found.")
    lines.append("")
    if trace_summary.traces:
        lines.extend(_hotspot_sections(trace_summary, limit=limit))

    return "\n".join(lines)


def _shorten(name: str, width: int = 200) -> str:
    return name if len(name) <= width else f"{name[: width - 3]}..."


def _hotspot_sections(trace_summary: TraceSummary, *, limit: int) -> list[str]:
    lines = [
        "## Compile Time",
        "",
        "Summed over all files. Headers and templates also count what they include or instantiate.",
        "",
        f"- Parsing (frontend): {format_ms(trace_summary.frontend_ms)}",
        f"- Code generation (backend): {format_ms(trace_summary.backend_ms)}",
        "",
    ]
    for kind, title in HOTSPOT_TITLES.items():
        items = trace_summary.slowest(kind, limit)
        readable = demangle(item.name for item in items) if kind == "functions" else {}
        lines.append(f"## {title}")
        for item in items:
            name = _shorten(readable.get(item.name, item.name))
            line = (
                f"- {format_ms(item.total_ms)} "
                f"({item.count}x, avg {item.total_ms / item.count:.1f} ms): `{name}`"
            )
            if item.included_by:
                line += f", most often from `{item.included_by.most_common(1)[0][0]}`"
            lines.append(line)
        if not items:
            lines.append("- None recorded.")
        lines.append("")
    return lines


def _edge_section(title: str, edges: list[BuildEdge], summary: NinjaSummary) -> list[str]:
    lines = [f"## {title}"]
    if not edges:
        lines.append("- No matching Ninja edges.")
    else:
        for edge in edges:
            category = classify_output(edge.output)
            files = _unity_suffix(summary.unity_sources.get(edge.output, []))
            lines.append(f"- {format_ms(edge.duration_ms)} [{category}]: `{edge.output}`{files}")
    lines.append("")
    return lines


def _hotspots_to_json(trace_summary: TraceSummary, *, limit: int) -> dict[str, Any]:
    payload: dict[str, Any] = {}
    for kind in HOTSPOT_TITLES:
        items = trace_summary.slowest(kind, limit)
        readable = demangle(item.name for item in items) if kind == "functions" else {}
        payload[kind] = [
            {
                "name": readable.get(item.name, item.name),
                "total_ms": item.total_ms,
                "count": item.count,
                **(
                    {"included_by": dict(item.included_by.most_common(5))}
                    if kind == "headers"
                    else {}
                ),
            }
            for item in items
        ]
    return payload


def build_json(summary: NinjaSummary, trace_summary: TraceSummary, *, limit: int) -> dict[str, Any]:
    """Build a machine-readable report payload."""
    return {
        "edge_count": len(summary.edges),
        "categories": category_totals(summary.edges),
        "link_edges": [
            _edge_to_json(edge, summary)
            for edge in sorted(summary.edges, key=lambda edge: edge.duration_ms, reverse=True)
            if classify_output(edge.output) == "link/archive"
        ][:limit],
        "slowest_edges": [_edge_to_json(edge, summary) for edge in summary.slowest_edges[:limit]],
        "generated_edges": [
            _edge_to_json(edge, summary) for edge in summary.generated_edges[:limit]
        ],
        "rebuilt_outputs": [
            {
                "output": item.output,
                "count": item.count,
                "total_ms": item.total_ms,
                "max_ms": item.max_ms,
            }
            for item in summary.rebuilt_outputs[:limit]
        ],
        "time_traces": [
            {
                "path": str(trace.path),
                "unity_sources": trace.unity_sources,
                "total_ms": trace.total_ms,
                "top_events": [
                    {"label": label, "duration_ms": duration_ms}
                    for label, duration_ms in trace.top_events
                ],
            }
            for trace in trace_summary.traces[:limit]
        ],
        "compile_time": {
            "frontend_ms": trace_summary.frontend_ms,
            "backend_ms": trace_summary.backend_ms,
        },
        "hotspots": _hotspots_to_json(trace_summary, limit=limit),
    }


def _edge_to_json(edge: BuildEdge, summary: NinjaSummary) -> dict[str, Any]:
    return {
        "output": edge.output,
        "unity_sources": summary.unity_sources.get(edge.output, []),
        "duration_ms": edge.duration_ms,
        "start_ms": edge.start_ms,
        "end_ms": edge.end_ms,
        "category": classify_output(edge.output),
        "command_hash": edge.command_hash,
    }


def category_totals(edges: list[BuildEdge]) -> dict[str, dict[str, int]]:
    totals: dict[str, dict[str, int]] = {}
    for edge in edges:
        entry = totals.setdefault(classify_output(edge.output), {"count": 0, "duration_ms": 0})
        entry["count"] += 1
        entry["duration_ms"] += edge.duration_ms
    return totals


def write_snapshot(
    build_dir: Path,
    output_dir: Path,
    *,
    previous: list[BuildEdge] | None = None,
    wall_seconds: float | None = None,
    ninja_log: Path | None = None,
    limit: int = 15,
) -> str:
    """Save cheap Ninja timings and raw evidence without scanning the SDK for traces."""
    log = ninja_log or build_dir / ".ninja_log"
    edges = parse_ninja_log(log)
    if previous is not None:
        if edges[: len(previous)] == previous:
            edges = edges[len(previous) :]
        else:
            # Ninja may compact its accumulated log before starting a build.
            old = set(previous)
            edges = [edge for edge in edges if edge not in old]
    summary = summarize_ninja_log(edges, limit=limit, build_dir=build_dir)
    report = build_report(summary, TraceSummary(), limit=limit)
    payload = build_json(summary, TraceSummary(), limit=limit)
    payload["wall_seconds"] = wall_seconds
    output_dir.mkdir(parents=True, exist_ok=True)
    # A non-hidden name is uploaded by actions/upload-artifact without opting
    # into unrelated hidden build files.
    shutil.copyfile(log, output_dir / "ninja.log")
    (output_dir / "report.md").write_text(report, encoding="utf-8")
    write_json(output_dir / "report.json", payload)
    return report


def snapshot_summary(
    profile_dir: Path, *, limit: int = 10
) -> tuple[list[tuple[str, object]], list[tuple[str, str]]]:
    """Return job-summary facts and collapsed tables for a write_snapshot() directory."""
    try:
        report = read_json(profile_dir / "report.json")
    except (OSError, ValueError):
        return [], []
    if not isinstance(report, dict):
        return [], []
    edges = report.get("slowest_edges") or []
    slowest = md_table(
        ["Output", "Kind", "Time"],
        [
            [
                code_span(
                    format_list(edge.get("unity_sources") or [])
                    or str(edge.get("output", ""))[-100:]
                ),
                str(edge.get("category", "")),
                format_duration(int(edge.get("duration_ms", 0)) / 1000),
            ]
            for edge in edges[:limit]
        ],
        align=["left", "left", "right"],
        markdown=True,
    )
    categories = sorted(
        (report.get("categories") or {}).items(),
        key=lambda item: item[1].get("duration_ms", 0),
        reverse=True,
    )
    by_kind = md_table(
        ["Kind", "Commands", "Time (summed; commands overlap)"],
        [
            [
                kind,
                format_count(int(values.get("count", 0))),
                format_duration(int(values.get("duration_ms", 0)) / 1000),
            ]
            for kind, values in categories
        ],
        align=["left", "right", "right"],
    )
    facts: list[tuple[str, object]] = [
        ("Build steps run", format_count(int(report.get("edge_count", 0))))
    ]
    return facts, [
        (f"Slowest build steps (top {limit})", slowest if edges else ""),
        ("Build time by kind", by_kind if categories else ""),
    ]
