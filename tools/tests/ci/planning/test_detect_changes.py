"""Tests for detect_changes.py."""

from __future__ import annotations

import ast
import re
import string
from typing import TYPE_CHECKING

import pytest
from ci.planning import detect_changes
from ci.planning.detect_changes import (
    build_patterns,
    detect_builds,
    has_relevant_changes,
    is_build_input,
    workflow_name_for_platform,
)
from ci.planning.plan_platform import PLATFORMS as PLATFORM_WORKFLOWS
from hypothesis import given
from hypothesis import strategies as st
from qgc_tools.release_tag_check import GitQueryError

from ..._helpers import (
    REPO_ROOT,
    TOOLS_DIR,
    commit_files,
    git,
    load_action,
    load_workflow,
    workflow_names,
)
from .._workflows import expanded_steps, local_action, strings

if TYPE_CHECKING:
    from pathlib import Path

WORKFLOWS_DIR = REPO_ROOT / ".github" / "workflows"
REUSABLE_DETECTION = "./.github/workflows/_detect-changes.yml"
NATIVE_PLATFORMS = ("linux", "windows", "macos", "ios", "android")
DOCKER_PLATFORMS = ("docker-linux", "docker-android")
_EVENT_VARS = (
    "EVENT_NAME",
    "PR_BASE_SHA",
    "PR_HEAD_SHA",
)


@pytest.fixture
def event(monkeypatch: pytest.MonkeyPatch, git_repo: Path) -> pytest.MonkeyPatch:
    """Clear the workflow's event inputs and run inside a one-commit repository."""
    for name in _EVENT_VARS:
        monkeypatch.delenv(name, raising=False)
    commit_files(git_repo, {"README.md": "base\n"}, "base")
    monkeypatch.chdir(git_repo)
    return monkeypatch


def _should_build() -> bool:
    return detect_builds(["linux"]).builds["linux"]


@pytest.mark.parametrize(("path", "expected"), [("src/Vehicle.cc", True), ("docs/a.md", False)])
def test_pull_request_builds_only_relevant_changes(
    event: pytest.MonkeyPatch, tmp_path: Path, path: str, expected: bool
) -> None:
    event.setenv("EVENT_NAME", "pull_request")
    event.setenv("GITHUB_REF_TYPE", "branch")
    event.setenv("PR_BASE_SHA", git(tmp_path, "rev-parse", "HEAD"))
    event.setenv("PR_HEAD_SHA", commit_files(tmp_path, {path: path}, path))
    assert _should_build() is expected


def test_changed_contents_hold_the_whole_file_from_before_and_after(
    event: pytest.MonkeyPatch, tmp_path: Path
) -> None:
    filler = "".join(f"# {line}\n" for line in range(50))
    path = "src/CMakeLists.txt"
    before, after = (f"CPMAddPackage(\n{filler}VERSION {n})" for n in (1, 2))
    commit_files(tmp_path, {path: before + "\n"}, "before")
    event.setenv("PR_BASE_SHA", git(tmp_path, "rev-parse", "HEAD"))
    commit_files(tmp_path, {path: after + "\n", "src/other.cc": "x\n"}, "after")
    contents = detect_changes.get_changed_contents([path])
    assert contents is not None
    assert contents[0].endswith(before)
    assert contents[1].endswith(after)
    assert "x" not in contents[1].splitlines()


def test_pull_request_with_unknown_diff_builds(
    event: pytest.MonkeyPatch, capsys: pytest.CaptureFixture[str]
) -> None:
    event.setenv("EVENT_NAME", "pull_request")
    event.setenv("PR_BASE_SHA", "f" * 40)
    event.setenv("PR_HEAD_SHA", "e" * 40)
    assert _should_build() is True
    assert "::warning::Unable to compute changed files" in capsys.readouterr().out


def test_tag_fails_when_git_cannot_answer(event: pytest.MonkeyPatch, tmp_path: Path) -> None:
    outside = tmp_path / "outside"
    outside.mkdir()
    event.chdir(outside)
    event.setenv("GIT_CEILING_DIRECTORIES", str(tmp_path))
    event.setenv("EVENT_NAME", "push")
    event.setenv("GITHUB_REF_TYPE", "tag")
    event.setenv("GITHUB_REF_NAME", "v5.1.4")
    with pytest.raises(GitQueryError):
        _should_build()


def _single(steps: list[dict], predicate) -> dict:
    (step,) = [s for s in steps if predicate(s)]
    return step


def _checkout(steps: list[dict]) -> dict:
    return _single(steps, lambda s: str(s.get("uses", "")).startswith("actions/checkout@"))


def test_reusable_workflow_runs_one_unconditional_detection() -> None:
    workflow = load_workflow("_detect-changes.yml")
    assert set(workflow["on"]["workflow_call"]["outputs"]) == {"should_build", "matrix"}
    job = workflow["jobs"]["detect"]
    assert job["outputs"] == {
        "should_build": "${{ steps.detect.outputs.should_build }}",
        "matrix": "${{ steps.detect.outputs.matrix }}",
    }
    steps = job["steps"]
    run = _single(steps, lambda s: "run" in s)
    assert run["id"] == "detect"
    assert "if" not in _checkout(steps)
    assert "if" not in run
    assert not any(str(s.get("uses", "")).startswith("./") for s in steps)


def test_detection_job_checks_out_and_passes_what_detect_builds_reads() -> None:
    steps = load_workflow("_detect-changes.yml")["jobs"]["detect"]["steps"]
    checkout = _checkout(steps)["with"]
    entries = set(checkout["sparse-checkout"].split())
    assert {
        "deploy/docker/variants.json",
        "tools/ci",
        "tools/qgc_tools",
    } <= entries
    # Pull requests diff the merge commit against its first parent; tags need full history.
    assert checkout["fetch-depth"] == (
        "${{ github.event_name == 'pull_request' && 2 || github.ref_type != 'tag' && 1 || 0 }}"
    )
    env = _single(steps, lambda s: "run" in s)["env"]
    assert env["EVENT_NAME"] == "${{ github.event_name }}"
    assert env["PR_BASE_SHA"] == "${{ github.event.pull_request.base.sha }}"
    assert env["PR_HEAD_SHA"] == "${{ github.event.pull_request.head.sha }}"


# Workflows whose build legs come from the planner's matrix output.
MATRIX_WORKFLOWS = {"android.yml", "docker.yml", "windows.yml"}


def test_reusable_detection_callers_consume_should_build_and_planned_matrices() -> None:
    callers = set()
    for workflow in workflow_names():
        jobs = load_workflow(workflow).get("jobs") or {}
        text = (WORKFLOWS_DIR / workflow).read_text(encoding="utf-8")
        for name, job in jobs.items():
            if job.get("uses") == REUSABLE_DETECTION:
                callers.add(workflow)
                consumed = set(re.findall(rf"needs\.{re.escape(name)}\.outputs\.(\w+)", text))
                expected = (
                    {"should_build", "matrix"} if workflow in MATRIX_WORKFLOWS else {"should_build"}
                )
                assert consumed == expected, workflow
    assert {"linux.yml", "macos.yml", "ios.yml", *MATRIX_WORKFLOWS} <= callers


@pytest.mark.parametrize(
    ("workflow", "platform"),
    [("android.yml", "android"), ("docker.yml", "docker"), ("windows.yml", "windows")],
)
def test_matrix_workflows_build_the_planned_legs(workflow: str, platform: str) -> None:
    jobs = load_workflow(workflow)["jobs"]
    assert jobs["changes"] == {"uses": REUSABLE_DETECTION, "with": {"platform": platform}}
    assert jobs["build"]["needs"] == "changes"
    assert jobs["build"]["if"] == "needs.changes.outputs.should_build == 'true'"
    assert jobs["build"]["strategy"]["matrix"] == {
        "include": "${{ fromJSON(needs.changes.outputs.matrix) }}"
    }


@pytest.mark.parametrize(
    "platform",
    [
        "linux",
        "windows",
        "macos",
        "ios",
        "android",
        "docker-linux",
        "docker-android",
    ],
)
@pytest.mark.parametrize(
    "filename",
    [
        "CMakeLists.txt",
        "CMakePresets.json",
        ".github/build-config.json",
        ".github/workflows/_detect-changes.yml",
        "tools/moccache/core.py",
        "tools/common/config.py",
        "tools/configs/ccache.conf",
        "tools/setup/install_qt.py",
        "tools/setup/qt_installer/install.py",
        "tools/setup/install_dependencies/_common.py",
    ],
)
def test_shared_build_inputs_trigger_all_platforms(platform: str, filename: str) -> None:
    assert has_relevant_changes([filename], platform)


def _building(files: list[str]) -> set[str]:
    return {
        platform for platform in detect_changes.PLATFORMS if has_relevant_changes(files, platform)
    }


@pytest.mark.parametrize(
    "files",
    [
        ["tools/uv.lock"],
        ["tools/pyproject.toml"],
        ["tools/pyproject.toml", "tools/uv.lock"],
        ["tools/uv.lock", "docs/en/index.md", "tools/README.md"],
    ],
)
def test_python_environment_changes_alone_build_only_linux(files: list[str]) -> None:
    assert _building(files) == {"linux"}


def test_python_environment_changes_do_not_narrow_other_changes() -> None:
    assert _building(["tools/uv.lock", "src/Vehicle/Vehicle.cc"]) == set(NATIVE_PLATFORMS)
    assert _building(["tools/uv.lock", "deploy/docker/Dockerfile"]) == {"linux", *DOCKER_PLATFORMS}
    # Other environment inputs still build everything.
    assert _building(["tools/.python-version"]) == set(detect_changes.PLATFORMS)


@pytest.mark.parametrize(
    "path",
    [
        "README.md",
        "src/GeoMap/README.md",
        "test/README.md",
        "cmake/README.md",
        "tools/README.md",
        "tools/ci/README.md",
        "tools/setup/NOTES.md",
        ".github/actions/README.md",
        "deploy/docker/README.md",
        "android/NOTES.md",
    ],
)
def test_markdown_never_builds(path: str) -> None:
    assert _building([path]) == set()


@pytest.mark.parametrize(
    "path",
    [
        "tools/analyze.py",
        "tools/analyzers/clang_tidy.py",
        "tools/ci_script_index.py",
        "tools/pre_commit.py",
        "tools/validate_configs.py",
        "tools/debuggers/profile.py",
        "tools/terrain/cli.py",
        "tools/ci/planning/analysis_matrix.py",
        "tools/ci/publish/aws_upload.py",
        "tools/ci/publish/pages_site.py",
        "tools/ci/publish/publish_decide.py",
        "tools/ci/publish/release_assets.py",
        "tools/ci/reporting/generate_build_results_comment.py",
        "tools/ci/runner/runner_image.py",
    ],
)
def test_scripts_that_no_platform_build_runs_never_build(path: str) -> None:
    assert _building([path]) == set()


@pytest.mark.parametrize(
    "path",
    [
        "src/CMakeLists.txt",
        "src/Vehicle/CMakeLists.txt",
        "src/MapTiles/Sources.cmake",
        "test/CMakeLists.txt",
        "cmake/CustomOptions.cmake",
        ".github/actions/cache/action.yml",
        "tools/ci/cache/cache_plan.py",
    ],
)
def test_build_system_changes_still_build_docker(path: str) -> None:
    assert _building([path]) == set(detect_changes.PLATFORMS)


def _platform_build_references() -> set[str]:
    """tools/ paths named by the platform workflows, the local actions they use, and CMake."""
    documents = [load_workflow(f"{platform}.yml") for platform in PLATFORM_WORKFLOWS]
    actions = {
        name
        for document in documents
        for job in document["jobs"].values()
        for step in expanded_steps(job.get("steps"))
        if (name := local_action(step))
    }
    documents += [load_action(name) for name in sorted(actions)]
    texts = [text for document in documents for text in strings(document)]
    for root in ("CMakeLists.txt", "cmake", "src", "test"):
        path = REPO_ROOT / root
        for cmake_file in [path] if path.is_file() else path.rglob("*"):
            if cmake_file.name == "CMakeLists.txt" or ".cmake" in cmake_file.suffixes:
                texts += re.findall(
                    r"CMAKE_SOURCE_DIR[}@]/(tools/[\w./-]+)", cmake_file.read_text(encoding="utf-8")
                )
    return {
        match.rstrip("./")
        for text in texts
        for match in re.findall(r"(?<![\w-])tools/[\w./-]+", text)
    }


def _imported_tools_modules(script: Path) -> set[Path]:
    """Files under tools/ that *script* imports: absolute, `tools.`-prefixed, or relative."""
    package = script.parent.relative_to(TOOLS_DIR).parts
    modules: list[str] = []
    for node in ast.walk(ast.parse(script.read_text(encoding="utf-8"))):
        if isinstance(node, ast.Import):
            modules += [alias.name for alias in node.names]
        elif isinstance(node, ast.ImportFrom):
            base = package[: len(package) - node.level + 1] if node.level else ()
            module = ".".join([*base, *([node.module] if node.module else [])])
            modules += [module, *(f"{module}.{alias.name}" for alias in node.names)]
    found: set[Path] = set()
    for module in modules:
        parts = module.removeprefix("tools.").split(".")
        for length in range(len(parts), 0, -1):
            candidate = TOOLS_DIR.joinpath(*parts[:length])
            for file in (candidate.with_suffix(".py"), candidate / "__init__.py"):
                if file.is_file():
                    found.add(file)
    return found


def test_nothing_a_platform_build_runs_is_marked_as_not_a_build_input() -> None:
    pending: list[Path] = []
    # A build only adds qmllint's warnings with analyze.py, whose own tests cover a change to it.
    for reference in _platform_build_references() - {"tools/.venv", "tools/analyze.py"}:
        path = REPO_ROOT / reference
        pending += path.rglob("*.py") if path.is_dir() else [path] if path.is_file() else []
    files: set[Path] = set()
    while pending:
        path = pending.pop()
        if path not in files:
            files.add(path)
            if path.suffix == ".py":
                pending += _imported_tools_modules(path)
    inputs = {path.relative_to(REPO_ROOT).as_posix() for path in files}
    # The scan reaches scripts that workflows, actions and CMake name, and the modules they import.
    assert {
        "tools/ci/compile/cmake_helper.py",
        "tools/ci/packaging/macho_bundle_audit.py",
        "tools/common/gh_actions.py",
        "tools/debuggers/valgrind.supp",
        "tools/generators/mavlink_enums.py",
        "tools/setup/install_dependencies/_debian.py",
        "tools/uv.lock",
    } <= inputs
    assert sorted(path for path in inputs if not is_build_input(path)) == []


@pytest.mark.parametrize(
    "filename", ["variants.json", "_variants.py", "run_docker.py", "docker_helper.py"]
)
def test_variant_inputs_trigger_docker_builds(filename: str) -> None:
    for platform in ("docker-linux", "docker-android"):
        assert has_relevant_changes([f"deploy/docker/{filename}"], platform)
    assert not has_relevant_changes([f"deploy/docker/{filename}"], "linux")


class TestHasRelevantChanges:
    def test_workflow_and_deploy_files_build_only_their_platform(self) -> None:
        assert _building([".github/workflows/linux.yml"]) == {"linux"}
        assert _building([".github/workflows/docker.yml"]) == set(DOCKER_PLATFORMS)
        assert _building(["deploy/macos/Info.plist"]) == {"macos"}

    def test_android_dir_only_triggers_android(self) -> None:
        assert has_relevant_changes(["android/AndroidManifest.xml"], "android")
        assert not has_relevant_changes(["android/AndroidManifest.xml"], "linux")

    def test_setup_patterns_linux(self) -> None:
        assert has_relevant_changes(["tools/setup/install_dependencies/_debian.py"], "linux")
        assert has_relevant_changes(["tools/setup/foo-debian.sh"], "linux")
        assert has_relevant_changes(["tools/setup/build_gstreamer.py"], "linux")
        assert has_relevant_changes(["tools/setup/gstreamer/config.py"], "linux")
        assert not has_relevant_changes(["tools/setup/foo-windows.ps1"], "linux")

    def test_setup_patterns_windows(self) -> None:
        assert has_relevant_changes(["tools/setup/foo-windows.ps1"], "windows")
        assert not has_relevant_changes(["tools/setup/foo-debian.sh"], "windows")

    def test_setup_patterns_android_matches_all(self) -> None:
        assert has_relevant_changes(["tools/setup/anything.py"], "android")

    def test_setup_patterns_ios(self) -> None:
        assert has_relevant_changes(["tools/setup/foo-ios.sh"], "ios")
        assert has_relevant_changes(["tools/setup/foo-macos.sh"], "ios")
        assert not has_relevant_changes(["tools/setup/foo-debian.sh"], "ios")


_PLATFORM = st.sampled_from(detect_changes.PLATFORMS)
_RELATIVE_PATH = st.lists(
    st.text(alphabet=string.ascii_letters + string.digits + "._-", min_size=1, max_size=12),
    min_size=1,
    max_size=4,
).map("/".join)
_CHANGED_FILE = st.one_of(
    st.just(""),
    _RELATIVE_PATH,
    st.builds(
        "{}/{}".format, st.sampled_from(["src", "docs", "tools/tests", "android"]), _RELATIVE_PATH
    ),
)


class TestRelevanceProperties:
    @given(files=st.lists(_CHANGED_FILE, max_size=8), platform=_PLATFORM)
    def test_a_diff_is_relevant_when_any_one_file_is(self, files: list[str], platform: str) -> None:
        relevant = has_relevant_changes(files, platform)
        assert relevant == any(has_relevant_changes([file], platform) for file in files)
        assert has_relevant_changes(files[::-1], platform) == relevant

    @given(path=_RELATIVE_PATH, platform=_PLATFORM)
    def test_shared_inputs_build_every_platform(self, path: str, platform: str) -> None:
        for root in ("cmake", "libs", ".github/actions", "tools/ci"):
            changed = f"{root}/{path}"
            assert has_relevant_changes([changed], platform) == is_build_input(changed)

    @given(path=_RELATIVE_PATH, platform=st.sampled_from(NATIVE_PLATFORMS))
    def test_sources_build_every_native_platform(self, path: str, platform: str) -> None:
        for root in ("src", "test", "resources", "translations"):
            changed = f"{root}/{path}"
            assert has_relevant_changes([changed], platform) == is_build_input(changed)

    @given(path=_RELATIVE_PATH, platform=_PLATFORM)
    def test_platform_inputs_build_their_platform(self, path: str, platform: str) -> None:
        workflow = workflow_name_for_platform(platform)
        changed = f"deploy/{platform}/{path}"
        assert has_relevant_changes([changed], platform) == is_build_input(changed)
        assert has_relevant_changes([f".github/workflows/{workflow}.yml"], platform)

    @given(path=_RELATIVE_PATH.filter(lambda path: not path.endswith(".qrc")), platform=_PLATFORM)
    def test_docs_and_tool_tests_never_build(self, path: str, platform: str) -> None:
        assert not has_relevant_changes([f"docs/{path}", f"tools/tests/{path}", ""], platform)

    @pytest.mark.parametrize("platform", detect_changes.PLATFORMS)
    def test_every_pattern_is_anchored(self, platform: str) -> None:
        assert all(pattern.pattern.startswith("^") for pattern in build_patterns(platform))
