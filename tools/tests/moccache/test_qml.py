"""Tests for the qmlcachegen cache, against a fake qmlcachegen that copies its input."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

import pytest
from moccache import core, stats

from .._helpers import REPO_ROOT, TOOLS_DIR

pytestmark = pytest.mark.windows

FAKE_QMLCACHEGEN = """
import os, sys
argv = sys.argv[1:]
if argv == ["--version"]:
    print("fake " + os.environ.get("FAKE_VERSION", "1.0"))
    sys.exit(0)
with open(os.environ["FAKE_LOG"], "a") as log:
    log.write("run\\n")
if "--fail" in argv:
    sys.exit(3)
if "--verbose" in argv:
    print("a warning")
if "-o" in argv:
    output = argv[argv.index("-o") + 1]
    with open(argv[-1]) as source, open(output, "w") as out:
        out.write("// " + source.read())
    if "--dump-aot-stats" in argv and argv[-1].endswith(".qml"):
        with open(output + ".aotstats", "w") as out:
            out.write(output)
"""

TYPES = """Module {{
    Component {{
        lineNumber: {line}
        lineNumberInResolvedFile: {line}
        name: "{name}"
        Signal {{ name: "changed"; lineNumber: {line} }}
    }}
}}
"""


@dataclass
class Build:
    """A build tree whose module has the QML files that the sources in repo/src were copied to."""

    root: Path
    monkeypatch: pytest.MonkeyPatch
    name: str = "build"
    extra: list[str] = field(default_factory=list)

    @property
    def dir(self) -> Path:
        return self.root / "repo" / self.name

    @property
    def module(self) -> Path:
        return self.dir / "qml" / "App"

    @property
    def qt(self) -> Path:
        return self.root / "qt" / "qml"

    @property
    def index(self) -> Path:
        return self.dir / "qmlcachegen-index"

    @property
    def tool(self) -> Path:
        return self.root / ("qmlcachegen.cmd" if sys.platform == "win32" else "qmlcachegen")

    def source(self, name: str) -> Path:
        return self.root / "repo" / "src" / name

    def output(self, name: str = "Main.qml") -> Path:
        return self.dir / f"{name}.cpp"

    def write(self, name: str, text: str) -> None:
        for directory in (self.source("."), self.module):
            directory.mkdir(parents=True, exist_ok=True)
            (directory / name).write_text(text)

    def main(self, *argv: str | Path) -> int:
        self.monkeypatch.setenv("MOCCACHE_BASEDIR", str(self.dir))
        self.monkeypatch.setattr(sys, "argv", ["moccache_launcher.py", *map(str, argv)])
        return core.main()

    def write_index(self) -> None:
        assert self.main("--index-qml", self.index, self.dir / "qml", self.qt) == 0

    def command(self, name: str = "Main.qml") -> list[str | Path]:
        """The arguments Qt's CMake commands pass."""
        return [
            *("--bare", "--resource-path", f"/qml/App/{name}"),
            *("-I", f"{self.dir.as_posix()}/qml/", "-I", self.qt, "-i", self.module / "qmldir"),
            *("--resource", self.dir / "files.qrc", "--dump-aot-stats", "--module-id=App(app)"),
            *(*self.extra, "-o", self.output(name), self.source(name)),
        ]

    def compile(self, name: str = "Main.qml", argv: list[str | Path] | None = None) -> int:
        return self.main("--qmlcachegen", self.tool, self.index, *(argv or self.command(name)))

    def runs(self) -> int:
        log = self.root / "runs.log"
        return len(log.read_text().splitlines()) if log.is_file() else 0

    def stats(self) -> list[str]:
        log = self.root / "cache" / "stats.log"
        return [line.split("\t")[0] for line in log.read_text(encoding="utf-8").splitlines()]


@pytest.fixture
def build(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Build:
    script = tmp_path / "fake.py"
    script.write_text(FAKE_QMLCACHEGEN)
    if sys.platform == "win32":
        (tmp_path / "qmlcachegen.cmd").write_text(f'@"{sys.executable}" "{script}" %*\n')
    else:
        tool = tmp_path / "qmlcachegen"
        tool.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{script}" "$@"\n')
        tool.chmod(0o755)
    for name in ("MOCCACHE_DISABLE", "MOCCACHE_MAX_SIZE"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("MOCCACHE_DIR", str(tmp_path / "cache"))
    monkeypatch.setenv("MOCCACHE_STATS", "1")
    monkeypatch.setenv("FAKE_LOG", str(tmp_path / "runs.log"))

    build = Build(tmp_path, monkeypatch)
    build.write("Main.qml", 'import "my-lib.js" as Lib\nPanel { Fancy {} }\n')
    build.write("Panel.qml", "Icon {}\n")
    build.write("Icon.qml", "Item {}\n")
    build.write("FancyV2.qml", "Item {}\n")
    build.write("my-lib.js", "function f() {}\n")
    build.write("Unrelated.qml", "Item {}\n")
    (build.module / "qmldir").write_text("module App\nFancy 1.0 FancyV2.qml\n")
    (build.module / "App.qmltypes").write_text(TYPES.format(line=1, name="Vehicle"))
    (build.dir / "files.qrc").write_text(f"<file>{build.dir}/Main.qml</file>\n")
    build.qt.mkdir(parents=True)
    (build.qt / "Item.qml").write_text("QtObject {}\n")
    return build


@pytest.mark.parametrize(
    ("path", "content", "expected"),
    [
        pytest.param("module/Main.qml", "Panel {}\n", "miss-qml-file-changed", id="itself"),
        pytest.param("module/Panel.qml", "Item {}\n", "miss-qml-import-changed", id="named"),
        pytest.param("module/Icon.qml", "Text {}\n", "miss-qml-import-changed", id="indirect"),
        pytest.param("module/FancyV2.qml", "X {}\n", "miss-qml-import-changed", id="qmldir-name"),
        pytest.param("module/my-lib.js", "var x\n", "miss-qml-import-changed", id="script"),
        pytest.param("module/sub/Icon.qml", "X {}\n", "miss-qml-import-changed", id="new-namesake"),
        pytest.param("module/Unrelated.qml", "Text {}\n", "hit-qml", id="unrelated"),
        pytest.param(
            "module/App.qmltypes", TYPES.format(line=9, name="Vehicle"), "hit-qml", id="line-moved"
        ),
        pytest.param(
            "module/App.qmltypes",
            TYPES.format(line=1, name="Fact"),
            "miss-qml-types-changed",
            id="type",
        ),
        pytest.param("module/qmldir", "module App\n", "miss-qml-types-changed", id="qmldir"),
        pytest.param("qt/Item.qml", "Text {}\n", "miss-qml-types-changed", id="qt"),
        pytest.param("files.qrc", "<file>New.qml</file>\n", "miss-qml-args-changed", id="resource"),
    ],
)
def test_only_what_a_file_may_read_changes_its_key(
    build: Build, path: str, content: str, expected: str
) -> None:
    build.write_index()
    build.compile()
    root, _, name = path.partition("/")
    changed = {"module": build.module, "qt": build.qt}.get(root, build.dir) / (name or root)
    changed.parent.mkdir(exist_ok=True)
    changed.write_text(content)
    if name == "Main.qml":
        build.source(name).write_text(content)
    build.write_index()

    assert build.compile() == 0
    assert build.stats() == ["miss-qml-first-seen", expected]
    assert build.runs() == (1 if expected == "hit-qml" else 2)
    assert build.output().read_text() == "// " + build.source("Main.qml").read_text()


def test_new_compiler_misses(build: Build) -> None:
    build.write_index()
    build.compile()
    build.monkeypatch.setenv("FAKE_VERSION", "2.0")
    (build.root / "cache" / "moc-versions").unlink()
    build.compile()
    assert build.stats()[-1] == "miss-qml-compiler-changed"


@pytest.mark.parametrize("cache", [False, True])
def test_ninja_rebuilds_importers_when_module_changes(build: Build, cache: bool) -> None:
    repo = build.dir.parent
    shutil.copytree(
        TOOLS_DIR / "moccache",
        repo / "tools/moccache",
        ignore=shutil.ignore_patterns("__pycache__"),
    )
    shutil.copy(TOOLS_DIR / "moccache_launcher.py", repo / "tools")
    stamp = build.dir / ".qt/Imported_qml.txt"
    stamp.parent.mkdir()
    stamp.touch()
    args = " ".join(f"[[{arg}]]" for arg in build.command())
    (repo / "CMakeLists.txt").write_text(f"""
cmake_minimum_required(VERSION 3.25)
project(QmlLauncher NONE)
include("{(REPO_ROOT / "cmake/Launchers.cmake").as_posix()}")
set(QT_QML_OUTPUT_DIRECTORY "{build.module.parent.as_posix()}")
set(QT6_INSTALL_PREFIX "{build.qt.parent.as_posix()}")
set(QT6_INSTALL_QML qml)
set(QGC_MOCCACHE_PYTHON "{Path(sys.executable).as_posix()}")
set_property(GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE {cache})
add_executable(Qt6::qmlcachegen IMPORTED)
set_property(TARGET Qt6::qmlcachegen PROPERTY IMPORTED_LOCATION "{build.tool.as_posix()}")
add_custom_target(Imported)
add_custom_target(Imported_copy_qml)
set_target_properties(Imported PROPERTIES
    QT_QML_MODULE_OUTPUT_DIRECTORY "{build.module.as_posix()}"
    QT_QML_MODULE_PLUGIN_TYPES_FILE "{build.module.as_posix()}/App.qmltypes")
qgc_config_qmlcachegen_launcher()
add_custom_command(OUTPUT Main.qml.cpp COMMAND Qt6::qmlcachegen {args} DEPENDS Qt6::qmlcachegen VERBATIM)
function(_qt_internal_qml_get_cachegen_compiled_file)
    set(_cpp "{build.output().as_posix()}" PARENT_SCOPE)
endfunction()
set_property(TARGET Imported PROPERTY QT_QML_MODULE_QML_FILES "{build.source("Main.qml").as_posix()}")
set_property(TARGET Imported PROPERTY SOURCES "{build.output().as_posix()}")
_qgc_track_qml_imports(Imported)
qgc_order_qmlcachegen()
add_custom_target(Consumer ALL DEPENDS Main.qml.cpp)
""")
    subprocess.run(["cmake", "-G", "Ninja", "-S", repo, "-B", build.dir], check=True)

    def rebuild(expected_runs: int) -> None:
        subprocess.run(["cmake", "--build", build.dir], check=True)
        assert build.runs() == expected_runs

    rebuild(1)
    rebuild(1)
    (build.module / "qmldir").write_text("module App\n")
    rebuild(2)
    (build.module / "App.qmltypes").write_text(TYPES.format(line=1, name="Fact"))
    rebuild(3)
    timestamp = build.output().stat().st_mtime_ns
    build.write("Icon.qml", "Text {}\n")
    stamp.touch()
    rebuild(4)
    if cache:
        assert build.output().stat().st_mtime_ns == timestamp
        (build.module / "App.qmltypes").write_text(TYPES.format(line=12, name="Fact"))
        rebuild(4)
        assert len(build.stats()) == 4
        build.write("Unrelated.qml", "Text {}\n")
        stamp.touch()
        rebuild(4)
        assert len(build.stats()) == 4
        assert build.output().stat().st_mtime_ns == timestamp


def test_sibling_build_restores_every_output_with_its_own_paths(build: Build) -> None:
    build.write_index()
    build.compile()
    other = Build(build.root, build.monkeypatch, "other")
    shutil.copytree(build.dir, other.dir, ignore=shutil.ignore_patterns("*.cpp*", "*-index"))
    (other.dir / "files.qrc").write_text(f"<file>{other.dir}/Main.qml</file>\n")
    other.write_index()
    assert other.compile() == 0
    assert build.runs() == 1
    assert other.output().read_bytes() == build.output().read_bytes()
    assert Path(f"{other.output()}.aotstats").read_text() == str(other.output())


def test_script_has_no_statistics_to_restore(build: Build) -> None:
    build.write_index()
    for _ in range(2):
        assert build.compile("my-lib.js") == 0
    assert build.stats()[-1] == "hit-qml"
    assert not Path(f"{build.output('my-lib.js')}.aotstats").exists()


def test_damaged_entry_is_replaced(build: Build) -> None:
    build.write_index()
    build.compile()
    (entry,) = (build.root / "cache").glob("??/*/outputs")
    entry.write_bytes(entry.read_bytes()[:-3])
    for _ in range(2):
        assert build.compile() == 0
    assert build.stats()[1:] == ["miss-cache-unreadable", "hit-qml"]


@pytest.mark.parametrize(
    ("extra", "result"),
    [
        pytest.param(["--verbose"], 0, id="prints"),
        pytest.param(["--fail"], 3, id="fails"),
        pytest.param(["-I", "elsewhere"], 0, id="directory-not-indexed"),
        pytest.param(["-x"], 0, id="unknown-option"),
        pytest.param(["--other=file"], 0, id="unknown-value"),
    ],
)
def test_run_that_the_key_may_not_cover_is_not_cached(
    build: Build, capfd: pytest.CaptureFixture[str], extra: list[str], result: int
) -> None:
    build.extra = extra
    build.write_index()
    assert [build.compile(), build.compile()] == [result, result]
    assert build.runs() == 2
    assert not list((build.root / "cache").glob("??/*/outputs"))
    assert capfd.readouterr().out.count("a warning") == (2 if extra == ["--verbose"] else 0)


def test_other_uses_of_qmlcachegen_pass_through(build: Build) -> None:
    build.write_index()
    loader: list[str | Path] = ["--resource-name", "app", "@list.rsp"]
    assert [build.compile(argv=loader), build.compile(argv=loader)] == [0, 0]
    assert build.runs() == 2


def test_disabled_or_without_index_runs_qmlcachegen(build: Build) -> None:
    build.write_index()
    build.compile()
    build.monkeypatch.setenv("MOCCACHE_DISABLE", "1")
    build.compile()
    build.monkeypatch.delenv("MOCCACHE_DISABLE")
    build.index.unlink()
    assert build.compile() == 0
    assert build.runs() == 3


def test_failed_index_leaves_no_old_one(build: Build, capsys: pytest.CaptureFixture[str]) -> None:
    build.write_index()
    build.monkeypatch.setattr(os, "walk", lambda *_, **__: [(str(build.dir), [], ["qmldir"])])
    build.write_index()
    assert not build.index.exists()
    assert "not caching qmlcachegen" in capsys.readouterr().err


def test_report_counts_qml_apart_from_moc(build: Build, capsys: pytest.CaptureFixture[str]) -> None:
    build.write_index()
    for _ in range(3):
        build.compile()
    # An evicted entry has the same kind for both tools
    with (build.root / "cache" / "stats.log").open("a", encoding="utf-8") as log:
        log.write("hit\ta.h\t0\t\t\nmiss-cache-evicted\tb.h\t0\t\t\n")
        log.write("miss-cache-evicted\tC.qml\t0\t\t\n")
    result = stats.collect_stats(build.dir)
    assert (result.hits, result.misses) == (1, 1)
    assert (result.qml_hits, result.qml_misses) == (2, 2)

    capsys.readouterr()
    assert build.main("--show-stats", "--build-dir", build.dir) == 0
    report = capsys.readouterr().out.splitlines()
    assert {"  hits     1", "  misses   1", "  QML hits     2", "  QML misses   2"} <= set(report)
