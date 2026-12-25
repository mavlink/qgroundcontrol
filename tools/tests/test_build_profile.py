"""Tests for qgc_tools/build_profile.py and the tools/build_profile.py CLI."""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import build_profile as build_profile_cli
import pytest
import qgc_tools.build_profile as profile
from qgc_tools.build_profile import (
    BuildEdge,
    TimeTrace,
    TraceSummary,
    build_json,
    build_report,
    classify_output,
    demangle,
    find_time_traces,
    parse_ninja_log,
    parse_time_trace,
    summarize_ninja_log,
    write_snapshot,
)

from ._helpers import get_step, get_steps, load_workflow


def test_summarize_ninja_log_reports_slowest_rebuilds_and_generated_steps() -> None:
    edges = [
        BuildEdge("CMakeFiles/app.dir/src/main.cc.o", 0, 120, 0, "a"),
        BuildEdge("CMakeFiles/app.dir/src/main.cc.o", 200, 330, 0, "b"),
        BuildEdge("src/Foo_autogen/mocs_compilation.cpp.o", 0, 90, 0, "c"),
        BuildEdge(".rcc/qmlcache/Foo_qml.cpp.o", 0, 180, 0, "d"),
        BuildEdge("Release/lib/libQGC.a", 0, 220, 0, "e"),
    ]

    summary = summarize_ninja_log(edges, limit=2)

    assert [edge.output for edge in summary.slowest_edges] == [
        "Release/lib/libQGC.a",
        ".rcc/qmlcache/Foo_qml.cpp.o",
    ]
    assert summary.rebuilt_outputs[0].output == "CMakeFiles/app.dir/src/main.cc.o"
    assert summary.rebuilt_outputs[0].count == 2
    assert [edge.output for edge in summary.generated_edges] == [
        ".rcc/qmlcache/Foo_qml.cpp.o",
        "src/Foo_autogen/mocs_compilation.cpp.o",
    ]


def test_classify_output_identifies_common_build_hotspots() -> None:
    assert classify_output(".rcc/qmlcache/Foo_qml.cpp.o") == "qmlcache"
    assert classify_output("src/Foo_autogen/mocs_compilation.cpp.o") == "autogen/moc"
    assert classify_output("src/.qt/rcc/qrc_resources.cpp.o") == "rcc"
    assert classify_output("src/qgroundcontrol_qmltyperegistrations.cpp.o") == "qmltyperegistration"
    assert classify_output("Release/lib/libQGC.a") == "link/archive"
    assert classify_output("CMakeFiles/app.dir/src/main.cc.o") == "compile"
    assert classify_output("CMakeFiles/app.dir/Release/main.cc.obj") == "compile"
    assert classify_output("Release/QGroundControl") == "link/archive"


def test_parse_time_trace_reads_compile_duration_and_expensive_events(tmp_path: Path) -> None:
    trace = tmp_path / "main.json"
    trace.write_text(
        json.dumps(
            {
                "traceEvents": [
                    {
                        "ph": "X",
                        "name": "ExecuteCompiler",
                        "dur": 250000,
                        "args": {"detail": "main.cc"},
                    },
                    {
                        "ph": "X",
                        "name": "Source",
                        "dur": 90000,
                        "args": {"detail": "QtCore/QObject"},
                    },
                    {"ph": "X", "name": "ParseClass", "dur": 50000, "args": {"detail": "Vehicle"}},
                ]
            }
        ),
        encoding="utf-8",
    )

    parsed = parse_time_trace(trace)

    assert parsed == TimeTrace(
        path=trace,
        total_ms=250.0,
        top_events=[("Source: QtCore/QObject", 90.0), ("ParseClass: Vehicle", 50.0)],
    )


def _write_trace(path: Path, events: list[dict]) -> None:
    path.write_text(json.dumps({"traceEvents": events}), encoding="utf-8")


def _timed(name: str, start: int, duration: int, detail: str = "") -> list[dict]:
    return [{"ph": "X", "name": name, "ts": start, "dur": duration, "args": {"detail": detail}}]


def _begin_end(name: str, start: int, duration: int, detail: str = "") -> list[dict]:
    return [
        {"ph": "b", "name": name, "ts": start, "id": 0, "args": {"detail": detail}},
        {"ph": "e", "name": name, "ts": start + duration, "id": 0},
    ]


@pytest.mark.parametrize("newer_clang", [False, True])
def test_find_time_traces_sums_headers_by_includer(tmp_path: Path, newer_clang: bool) -> None:
    for source in ("a", "b"):
        if newer_clang:
            outer, inner = (
                _begin_end("Source", 0, 9000, "o.h"),
                _begin_end("Source", 100, 4000, "i.h"),
            )
            headers = [outer[0], *inner, outer[1]]
        else:
            headers = [*_timed("Source", 100, 4000, "i.h"), *_timed("Source", 0, 9000, "o.h")]
        # A second header after o.h, and o.h including itself through i.h.
        headers += _timed("Source", 9000, 1000, "i.h") + _timed("Source", 200, 500, "o.h")
        _write_trace(tmp_path / f"{source}.json", headers)

    summary = find_time_traces(tmp_path)

    outer, inner = summary.slowest("headers", 5)
    assert (outer.name, outer.total_ms, outer.count) == ("o.h", 18.0, 2)
    assert not outer.included_by
    assert (inner.name, inner.total_ms, inner.count) == ("i.h", 10.0, 4)
    assert inner.included_by == {"o.h": 2}


def test_reports_sum_templates_functions_and_phases(
    tmp_path: Path, monkeypatch: pytest.MonkeyPatch
) -> None:
    for source, element in (("a", "int"), ("b", "std::pair<int, int>")):
        _write_trace(
            tmp_path / f"{source}.json",
            [
                *_timed("Frontend", 0, 2_000_000),
                *_timed("Backend", 0, 500_000),
                *_timed("Total Frontend", 0, 2_000_000),
                *_timed("InstantiateClass", 0, 3000, f"QList<{element}>::iterator"),
                *_timed("InstantiateFunction", 0, 1000, "f<int>"),
                *_timed("OptFunction", 0, 7000, "_Z1gv"),
            ],
        )
    monkeypatch.setattr(profile, "demangle", lambda names: dict.fromkeys(names, "g()"))

    traces = find_time_traces(tmp_path)
    report = build_report(summarize_ninja_log([], limit=5), traces, limit=5)
    payload = build_json(summarize_ninja_log([], limit=5), traces, limit=5)

    assert "- Parsing (frontend): 4.00s\n- Code generation (backend): 1.00s" in report
    assert "- 0.01s (2x, avg 7.0 ms): `g()`" in report
    assert payload["compile_time"] == {"frontend_ms": 4000.0, "backend_ms": 1000.0}
    hotspots = payload["hotspots"]
    assert len(hotspots["templates"]) == 3
    assert hotspots["template_families"] == [
        {"name": "QList<$>::iterator", "total_ms": 6.0, "count": 2},
        {"name": "f<$>", "total_ms": 2.0, "count": 2},
    ]
    assert hotspots["functions"] == [{"name": "g()", "total_ms": 14.0, "count": 2}]


def test_demangle_keeps_symbols_without_a_working_demangler(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    monkeypatch.setattr(profile.shutil, "which", lambda _name: None)
    assert demangle(["_Z1gv"]) == {"_Z1gv": "_Z1gv"}

    monkeypatch.setattr(profile.shutil, "which", lambda name: name)
    for returncode, stdout, expected in (
        (0, "g()\n", "g()"),
        (1, "g()\n", "_Z1gv"),
        (0, "", "_Z1gv"),
    ):
        completed = subprocess.CompletedProcess([], returncode, stdout, "")
        monkeypatch.setattr(profile, "run_captured", lambda *_a, _r=completed, **_k: _r)
        assert demangle(["_Z1gv"]) == {"_Z1gv": expected}


def test_find_time_traces_ignores_non_trace_json(tmp_path: Path) -> None:
    (tmp_path / "compile_commands.json").write_text("[]", encoding="utf-8")
    trace = tmp_path / "main.json"
    trace.write_text(
        json.dumps({"traceEvents": [{"ph": "X", "name": "ExecuteCompiler", "dur": 1000}]}),
        encoding="utf-8",
    )

    traces = find_time_traces(tmp_path).traces

    assert [item.path for item in traces] == [trace]


def test_build_report_includes_all_sections() -> None:
    summary = summarize_ninja_log(
        [
            BuildEdge("CMakeFiles/app.dir/src/main.cc.o", 0, 120, 0, "a"),
            BuildEdge(".rcc/qmlcache/Foo_qml.cpp.o", 0, 180, 0, "b"),
        ],
        limit=5,
    )
    trace = TimeTrace(
        path=Path("build/main.json"), total_ms=250.0, top_events=[("Source: QtCore/QObject", 90.0)]
    )

    report = build_report(summary, TraceSummary(traces=[trace]), limit=5)

    assert "Slowest Ninja Edges" in report
    assert "Generated Step Hotspots" in report
    assert "Most Rebuilt Outputs" in report
    assert "Slowest Time Traces" in report
    assert ".rcc/qmlcache/Foo_qml.cpp.o" in report
    assert "Source: QtCore/QObject" in report


def test_command_with_many_outputs_is_counted_once():
    edges = [
        BuildEdge("QGroundControl_autogen/timestamp", 0, 1000, 0, "a"),
        BuildEdge("/absolute/build/QGroundControl_autogen/timestamp", 0, 1000, 0, "a"),
        BuildEdge("QGroundControl_autogen/mocs_compilation.cpp", 0, 1000, 0, "a"),
        BuildEdge("Release/QGroundControl", 1000, 2000, 0, "b"),
    ]
    summary = summarize_ninja_log(edges, limit=15)
    assert len(summary.edges) == 2
    assert "Link and Archive Hotspots" in build_report(summary, TraceSummary(), limit=15)


def test_snapshot_does_not_recount_previous_build_or_noop(tmp_path):
    log = tmp_path / ".ninja_log"
    original = "# ninja log v5\n0\t100\t1\told.o\ta\n"
    log.write_text(original)
    previous = parse_ninja_log(log)
    log.write_text(original + "0\t250\t2\tRelease/app\tb\n")
    output = tmp_path / "profile"
    write_snapshot(tmp_path, output, previous=previous, wall_seconds=0.3)
    report = json.loads((output / "report.json").read_text())
    assert report["edge_count"] == 1
    assert report["link_edges"][0]["duration_ms"] == 250
    assert report["wall_seconds"] == 0.3
    assert (output / "ninja.log").read_text() == log.read_text()
    write_snapshot(tmp_path, output, previous=parse_ninja_log(log))
    assert json.loads((output / "report.json").read_text())["edge_count"] == 0


def test_snapshot_handles_ninja_log_compaction(tmp_path):
    log = tmp_path / ".ninja_log"
    log.write_text("0\t100\t1\ta.o\ta\n0\t200\t2\ta.o\tb\n")
    previous = parse_ninja_log(log)
    log.write_text("0\t200\t2\ta.o\tb\n0\t300\t3\tnew.o\tc\n")
    write_snapshot(tmp_path, tmp_path / "profile", previous=previous)
    report = json.loads((tmp_path / "profile/report.json").read_text())
    assert report["edge_count"] == 1
    assert report["slowest_edges"][0]["output"] == "new.o"


def test_cli_reports_json_and_skips_snapshot_without_ninja_log(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    (tmp_path / ".ninja_log").write_text("# ninja log v5\n0\t40\t0\ta.o\th\n", encoding="utf-8")
    assert build_profile_cli.main(["-B", str(tmp_path), "--json"]) == 0
    assert json.loads(capsys.readouterr().out)["edge_count"] == 1

    empty = tmp_path / "empty"
    empty.mkdir()
    assert build_profile_cli.main(["-B", str(empty), "--output-dir", str(tmp_path / "out")]) == 0
    assert "No Ninja log" in capsys.readouterr().out
    assert not (tmp_path / "out").exists()


def test_cli_snapshot_honors_ninja_log_and_limit(tmp_path: Path) -> None:
    log = tmp_path / "logs" / "custom.ninja_log"
    log.parent.mkdir()
    log.write_text("# ninja log v5\n0\t300\t0\ta.o\ta\n0\t200\t0\tb.o\tb\n0\t100\t0\tc.o\tc\n")
    output = tmp_path / "out"
    args = ["-B", str(tmp_path / "build"), "--ninja-log", str(log), "--limit", "1"]

    assert build_profile_cli.main([*args, "--output-dir", str(output)]) == 0

    report = json.loads((output / "report.json").read_text(encoding="utf-8"))
    assert [edge["output"] for edge in report["slowest_edges"]] == ["a.o"]
    assert (output / "ninja.log").read_text() == log.read_text()


def test_unity_units_are_named_by_their_files(tmp_path: Path) -> None:
    unit = "src/CMakeFiles/M.dir/Unity/unity_qmlcache_0_cxx.cxx"
    files = [f"M_{name}_qml.cpp" for name in "ABCDE"]
    (tmp_path / unit).parent.mkdir(parents=True)
    (tmp_path / unit).write_text(
        "/* generated by CMake */\n"
        + "".join(f'#include "../../../.rcc/qmlcache/{name}"\n\n' for name in files),
        encoding="utf-8",
    )
    _write_trace(tmp_path / f"{unit}.json", _timed("ExecuteCompiler", 0, 9000))
    log = tmp_path / ".ninja_log"
    log.write_text(f"# ninja log v5\n0\t9000\t0\t{unit}.o\th\n0\t5\t0\ta.o\ti\n", encoding="utf-8")

    summary = summarize_ninja_log(parse_ninja_log(log), limit=5, build_dir=tmp_path)
    traces = find_time_traces(tmp_path)
    payload = build_json(summary, traces, limit=5)
    assert [edge["unity_sources"] for edge in payload["slowest_edges"]] == [files, []]
    assert payload["time_traces"][0]["unity_sources"] == files

    shown = "M_A_qml.cpp, M_B_qml.cpp, M_C_qml.cpp, M_D_qml.cpp and 1 more"
    report = build_report(summary, traces, limit=5)
    assert f"`{unit}.o` ({shown})" in report
    assert f"{unit}.json` ({shown})" in report

    write_snapshot(tmp_path, tmp_path / "profile")
    _facts, tables = profile.snapshot_summary(tmp_path / "profile")
    assert f"`{shown}`" in tables[0][1]


def test_cli_json_out_writes_both_reports_from_one_trace_scan(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    (tmp_path / ".ninja_log").write_text("# ninja log v5\n0\t40\t0\ta.o\th\n", encoding="utf-8")
    scans: list[Path] = []
    monkeypatch.setattr(
        build_profile_cli, "find_time_traces", lambda root: scans.append(root) or TraceSummary()
    )
    json_out = tmp_path / "report.json"

    assert build_profile_cli.main(["-B", str(tmp_path), "--json-out", str(json_out)]) == 0

    assert capsys.readouterr().out.startswith("# Build Profile Report")
    assert json.loads(json_out.read_text(encoding="utf-8"))["edge_count"] == 1
    assert scans == [tmp_path.resolve()]


def test_cli_rejects_report_options_with_snapshot(tmp_path: Path) -> None:
    for option in (["--json"], ["--json-out", str(tmp_path / "r.json")], ["--step-summary"]):
        with pytest.raises(SystemExit):
            build_profile_cli.parse_args(["--output-dir", str(tmp_path), *option])


def test_cli_step_summary_collapses_the_report(
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    monkeypatch: pytest.MonkeyPatch,
    gh_summary: Path,
) -> None:
    (tmp_path / ".ninja_log").write_text("# ninja log v5\n0\t40\t0\ta.o\th\n", encoding="utf-8")
    (tmp_path / "CMakeCache.txt").write_text(
        "CMAKE_BUILD_TYPE:STRING=Release\nCMAKE_CXX_COMPILER:FILEPATH=/usr/bin/clang++\n",
        encoding="utf-8",
    )
    monkeypatch.setenv("GITHUB_SHA", "0123abc")
    compilers: list[str] = []
    monkeypatch.setattr(
        build_profile_cli,
        "_compiler_version",
        lambda compiler: compilers.append(compiler) or "Ubuntu clang version 14.0.0",
    )

    assert build_profile_cli.main(["-B", str(tmp_path), "--step-summary"]) == 0

    report = capsys.readouterr().out
    summary = gh_summary.read_text(encoding="utf-8")
    assert summary.startswith("### Build profile\n\n| Item | Value |")
    assert "| Build type | Release |" in summary
    assert "| Commit | `0123abc` |" in summary
    assert "| Compiler | `Ubuntu clang version 14.0.0` |" in summary
    assert compilers == ["/usr/bin/clang++"]
    assert (
        "<details><summary>Build hotspots (tools/build_profile.py)</summary>\n\n```\n"
        + report.rstrip()
        + "\n```\n\n</details>"
    ) in summary


def test_build_profile_workflow_summarizes_through_the_cli() -> None:
    steps = get_steps(load_workflow("build-profile.yml"), "profile")
    runs = "\n".join(step.get("run", "") for step in steps)
    assert "GITHUB_STEP_SUMMARY" not in runs
    assert "curl " not in runs
    assert "/tmp/" not in runs
    assert "--step-summary" in get_step(steps, "Report build hotspots")["run"]
