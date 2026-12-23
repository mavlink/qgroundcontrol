"""Select the Docker workflow's build legs for plan_platform.py.

The variant set (base images, build args, artifact patterns) is defined once in
deploy/docker/variants.json and shared with run_docker.py and gen_compose.py, so
this planner stays a thin selector over that source.
"""

from __future__ import annotations

import fnmatch
import re
from typing import Any

from qgc_tools.docker_variants import load_variants

from ci.planning.detect_changes import get_changed_contents, is_build_input, is_source_cmake

# What a distribution's packages, compiler or network can break differently on each image.
_DEPENDENCY_CALL = re.compile(
    r"\b(CPM\w*Package|FetchContent_\w+|ExternalProject_\w+|find_\w+|pkg_\w+)\s*\(", re.IGNORECASE
)


def build_args_str(build_args: dict[str, str]) -> str:
    """Render an ordered build-arg map as the newline-joined KEY=VALUE the action expects."""
    return "\n".join(f"{key}={value}" for key, value in build_args.items())


def plan_builds(
    event_name: str,
    linux_changed: bool,
    android_changed: bool,
    *,
    full_matrix: bool = False,
    should_build: bool = True,
    push_target: str = "",
) -> list[dict[str, Any]]:
    """Return the matrix include-list; empty when nothing builds.

    ``should_build`` False (a tag that is not a Stable* release tag) yields no legs regardless
    of event. Every leg carries the same ``push_target`` registry ('' for no push).
    """
    if not should_build:
        return []

    selected = {
        "linux": event_name != "pull_request" or linux_changed,
        "android": event_name != "pull_request" or android_changed,
    }

    return [
        {
            "platform": v["platform"],
            "target": v["target"],
            "variant": v["ci_variant"],
            "build_args": build_args_str(v["build_args"]),
            "artifact_pattern": v["artifact_pattern"],
            "package_pattern": v["package_pattern"],
            "push_target": push_target,
        }
        for v in load_variants()
        if selected.get(v["selector"], False)
        and (event_name != "pull_request" or full_matrix or v["id"] in {"ubuntu", "android"})
    ]


def _dependency_calls(cmake: str) -> list[str]:
    """Return the whole text of each dependency call, sorted so that moving one is no change."""
    calls = []
    for match in _DEPENDENCY_CALL.finditer(cmake):
        depth, end = 1, match.end()
        while depth and end < len(cmake):
            depth += {"(": 1, ")": -1}.get(cmake[end], 0)
            end += 1
        calls.append(cmake[match.start() : end])
    return sorted(calls)


def needs_full_matrix(files: list[str] | None) -> bool:
    """Unknown diffs and toolchain/package changes require every variant.

    A source directory's CMake file counts only when a call that declares or looks up a dependency
    changes. Most other edits add or remove a source file, which the representative variants build.
    """
    patterns = (
        ".github/build-config*.json",
        ".github/workflows/docker.yml",
        ".github/actions/docker/**",
        ".github/actions/free-disk-space/**",
        "tools/ci/compile/docker_helper.py",
        "tools/ci/planning/plan_docker_builds.py",
        "tools/ci/planning/plan_platform.py",
        "tools/ci/planning/detect_changes.py",
        ".github/workflows/_detect-changes.yml",
        "tools/ci/publish/attest_helper.py",
        "tools/ci/packaging/validate_native_package.py",
        "tools/ci/security/generate_cpm_sbom.py",
        "tools/ci/packaging/find_artifact.py",
        ".dockerignore",
        ".gitmodules",
        "CMakeLists.txt",
        "CMakePresets.json",
        "cmake/**",
        "deploy/docker/**",
        "deploy/linux/**",
        "tools/setup/**",
        "tools/common/**",
        "tools/qgc_tools/**",
        "tools/_bootstrap.py",
        "tools/.python-version",
        "tools/pyproject.toml",
        "tools/uv.lock",
        "tools/configs/ccache.conf",
        "tools/moccache/**",
        "tools/moccache_launcher.py",
        "libs/**",
        "android/**",
    )
    if files is None or any(
        fnmatch.fnmatchcase(path, pattern)
        for path in files
        if is_build_input(path)
        for pattern in patterns
    ):
        return True
    source_cmake = [path for path in files if is_source_cmake(path)]
    if not source_cmake:
        return False
    contents = get_changed_contents(source_cmake)
    if contents is None:
        return True
    before, after = contents
    return _dependency_calls(before) != _dependency_calls(after)
