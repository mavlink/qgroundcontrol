from __future__ import annotations

import fnmatch
import json
import re
import subprocess
import sys
from typing import TYPE_CHECKING

import pytest
from ci.planning import plan_docker_builds
from ci.planning.plan_docker_builds import (
    load_variants,
    needs_full_matrix,
    plan_builds,
)
from qgc_tools.docker_variants import resolve_push_target

from ..._helpers import REPO_ROOT

_DOCKER_DIR = REPO_ROOT / "deploy" / "docker"

if TYPE_CHECKING:
    from pathlib import Path


@pytest.mark.parametrize(
    "change",
    [
        {"build_args": {"BASE_REF": 1}},
        {"selector": "unknown"},
        {"target": None},
        {"ci_variant": ""},
        {"artifact_pattern": "", "package_pattern": ""},
    ],
)
def test_variant_loader_rejects_invalid_fields(tmp_path: Path, change: dict) -> None:
    variant = dict(load_variants()[0]) | change
    manifest = tmp_path / "variants.json"
    manifest.write_text(json.dumps({"variants": [variant]}))
    with pytest.raises(ValueError):
        load_variants(manifest)


@pytest.mark.parametrize("field", ["id", "ci_variant"])
def test_variant_loader_rejects_duplicate_identity(tmp_path: Path, field: str) -> None:
    variants = load_variants()[:2]
    variants[1][field] = variants[0][field]
    manifest = tmp_path / "variants.json"
    manifest.write_text(json.dumps({"variants": variants}))
    with pytest.raises(ValueError, match="duplicates"):
        load_variants(manifest)


# Build-arg strings pinned independently of variants.json so a bad edit to the
# JSON is caught here, not silently propagated into the CI matrix. Renovate
# bumps these digests together with variants.json (.github/renovate.json).
_LINUX_2204_BUILD_ARGS = "\n".join(
    [
        "BASE_REF=public.ecr.aws/docker/library/ubuntu:22.04@sha256:b000e69a50ff940390233025e7a337fb8469b509e2334fa4d018ac30f3e18cdb",
        "APT_EXTRA=gcc-12 g++-12",
        "CC_PIN=gcc-12",
        "CXX_PIN=g++-12",
        "BUILD_GSTREAMER=1",
    ]
)
_LINUX_2604_BUILD_ARGS = "BASE_REF=public.ecr.aws/docker/library/ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd"
_LINUX_DEBIAN_BUILD_ARGS = "\n".join(
    [
        "BASE_REF=public.ecr.aws/docker/library/debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e",
        "BUILD_GSTREAMER=1",
    ]
)
_LINUX_FEDORA_BUILD_ARGS = "\n".join(
    [
        "BASE_REF=public.ecr.aws/docker/library/fedora:45@sha256:a7d72ba2745b100a3351087472e5ee7b2450af7cf331e7673007e3817612839c",
        "SETUP_BASE=setup-base-dnf.sh",
        "DEP_PLATFORM=fedora",
    ]
)
_LINUX_ARCH_BUILD_ARGS = "\n".join(
    [
        "BASE_REF=public.ecr.aws/docker/library/archlinux:base@sha256:7ce4d7b3fadf988721f261c0905557907eaa30f6edc3ada279b0515cdfe567bc",
        "SETUP_BASE=setup-base-pacman.sh",
        "DEP_PLATFORM=arch",
    ]
)


def test_plan_builds_pull_request_filters_by_changes():
    assert plan_builds(
        "pull_request", linux_changed=True, android_changed=False, full_matrix=True
    ) == [
        {
            "platform": "Linux-Ubuntu-24.04",
            "target": "linux",
            "variant": "linux",
            "build_args": "BUILD_GSTREAMER=1",
            "artifact_pattern": "QGroundControl-*.AppImage",
            "package_pattern": "*.deb",
            "push_target": "",
        },
        {
            "platform": "Linux-Ubuntu-22.04",
            "target": "linux",
            "variant": "linux-2204",
            "build_args": _LINUX_2204_BUILD_ARGS,
            "artifact_pattern": "",
            "package_pattern": "*.deb",
            "push_target": "",
        },
        {
            "platform": "Linux-Ubuntu-26.04",
            "target": "linux",
            "variant": "linux-2604",
            "build_args": _LINUX_2604_BUILD_ARGS,
            "artifact_pattern": "",
            "package_pattern": "*.deb",
            "push_target": "",
        },
        {
            "platform": "Linux-Debian",
            "target": "linux",
            "variant": "linux-debian",
            "build_args": _LINUX_DEBIAN_BUILD_ARGS,
            "artifact_pattern": "",
            "package_pattern": "*.deb",
            "push_target": "",
        },
        {
            "platform": "Linux-Fedora",
            "target": "linux",
            "variant": "linux-fedora",
            "build_args": _LINUX_FEDORA_BUILD_ARGS,
            "artifact_pattern": "",
            "package_pattern": "*.rpm",
            "push_target": "",
        },
        {
            "platform": "Linux-Arch",
            "target": "linux",
            "variant": "linux-arch",
            "build_args": _LINUX_ARCH_BUILD_ARGS,
            "artifact_pattern": "",
            "package_pattern": "*.pkg.tar.zst",
            "push_target": "",
        },
        {
            "platform": "Linux-aarch64",
            "target": "linux-cross",
            "variant": "linux-aarch64",
            "build_args": "",
            "artifact_pattern": "Release/QGroundControl",
            "package_pattern": "",
            "push_target": "",
        },
    ]


def test_plan_builds_push_respects_should_build_false():
    assert plan_builds("push", linux_changed=True, android_changed=True, should_build=False) == []


def test_every_variant_has_required_fields():
    required = {
        "id",
        "ci_variant",
        "platform",
        "selector",
        "target",
        "image",
        "artifact_pattern",
        "package_pattern",
        "build_args",
    }
    for v in load_variants():
        assert required <= set(v), f"{v.get('id')} missing {required - set(v)}"
        assert v["selector"] in ("linux", "android")


def test_docker_compose_is_in_sync_with_variants():
    result = subprocess.run(
        [sys.executable, str(_DOCKER_DIR / "gen_compose.py"), "--check"],
        capture_output=True,
        text=True,
    )
    assert result.returncode == 0, result.stderr


def test_base_images_come_from_ecr_public_pinned_by_digest():
    # PR builds pull anonymously, and Docker Hub rate-limits anonymous pulls.
    dockerfile = (_DOCKER_DIR / "Dockerfile").read_text()
    refs = re.findall(r"^ARG BASE_REF=(\S+)$", dockerfile, re.MULTILINE)
    refs += [v["build_args"]["BASE_REF"] for v in load_variants() if "BASE_REF" in v["build_args"]]
    assert len(refs) == 6
    for ref in refs:
        assert re.fullmatch(
            r"public\.ecr\.aws/docker/library/[a-z0-9.-]+:[\w.-]+@sha256:[0-9a-f]{64}", ref
        ), ref


def test_renovate_bumps_every_pinned_base_image_together():
    # A bump that misses docker-compose.yml or this file's pinned build args fails CI.
    renovate = json.loads((REPO_ROOT / ".github/renovate.json").read_text(encoding="utf-8"))
    (manager,) = [
        manager
        for manager in renovate["customManagers"]
        if "/^deploy/docker/variants\\.json$/" in manager["managerFilePatterns"]
    ]
    (match_string,) = manager["matchStrings"]
    base_ref = re.compile(match_string.replace("(?<", "(?P<"))
    pinned = sorted(
        v["build_args"]["BASE_REF"] for v in load_variants() if "BASE_REF" in v["build_args"]
    )
    for path in (
        "deploy/docker/variants.json",
        "deploy/docker/docker-compose.yml",
        "tools/tests/ci/planning/test_plan_docker_builds.py",
    ):
        assert any(re.search(p.strip("/"), path) for p in manager["managerFilePatterns"]), path
        # config:recommended skips **/tests/** unless renovate.json sets ignorePaths itself.
        assert not any(fnmatch.fnmatch(path, ignored) for ignored in renovate["ignorePaths"]), path
        tracked = sorted(
            f"{m['depName']}:{m['currentValue']}@{m['currentDigest']}"
            for m in base_ref.finditer((REPO_ROOT / path).read_text(encoding="utf-8"))
        )
        assert tracked == pinned, path


def test_application_pr_uses_representative_docker_variants():
    plan = plan_builds("pull_request", True, True)
    assert [row["platform"] for row in plan] == [
        "Linux-Ubuntu-24.04",
        "Android",
    ]


@pytest.mark.parametrize(
    "files",
    [
        None,
        ["deploy/docker/Dockerfile"],
        ["cmake/CPack.cmake"],
        [".github/build-config.json"],
        ["tools/setup/install_dependencies/_debian.py"],
        [".github/actions/docker/action.yml"],
        ["tools/uv.lock"],
        ["tools/.python-version"],
    ],
)
def test_toolchain_and_unknown_diffs_use_full_matrix(files):
    assert needs_full_matrix(files)


_SOURCE_LIST = "qt_add_library(Geo STATIC\n    Geo.cc\n)\n"
_PACKAGE = "CPMAddPackage(\n    NAME geo\n    VERSION {}\n    OPTIONS $<IF:$<BOOL:1>,(a),(b)>\n)\n"


@pytest.mark.parametrize(
    ("before", "after", "full"),
    [
        (_SOURCE_LIST, _SOURCE_LIST.replace("Geo.cc", "Geo.cc\n    New.cc"), False),
        (_PACKAGE.format(1) + _SOURCE_LIST, _PACKAGE.format(1), False),
        (_PACKAGE.format(1) + _SOURCE_LIST, _SOURCE_LIST + _PACKAGE.format(1), False),
        (_PACKAGE.format(1), _PACKAGE.format(2), True),
        (_PACKAGE.format(1), _PACKAGE.format(1).replace("(b)", "(c)"), True),
        ("", _PACKAGE.format(1), True),
        ("find_package(Qt6 COMPONENTS Core)\n", "find_package(Qt6 COMPONENTS Quick)\n", True),
        ("pkg_check_modules(A a)\n", "", True),
    ],
)
def test_source_cmake_files_use_full_matrix_when_a_dependency_changes(
    monkeypatch, before, after, full
):
    monkeypatch.setattr(plan_docker_builds, "get_changed_contents", lambda paths: (before, after))
    for path in ("src/Utilities/Geo/CMakeLists.txt", "src/Utilities/Geo/GeographicLib.cmake"):
        assert needs_full_matrix([path]) is full


def test_source_cmake_files_with_unknown_contents_use_full_matrix(monkeypatch):
    monkeypatch.setattr(plan_docker_builds, "get_changed_contents", lambda paths: None)
    assert needs_full_matrix(["src/Vehicle/CMakeLists.txt"])


@pytest.mark.parametrize(
    "path",
    [
        "src/Vehicle/Vehicle.cc",
        ".github/ISSUE_TEMPLATE/bug.yml",
        ".github/workflows/analysis.yml",
        "tools/analyze.py",
        "tools/tests/setup/test_install_qt.py",
        "deploy/multipass/build.sh",
        "deploy/docker/README.md",
    ],
)
def test_unrelated_changes_do_not_require_full_matrix(path):
    assert not needs_full_matrix([path])


UPSTREAM = "mavlink/qgroundcontrol"


@pytest.mark.parametrize(
    ("ref", "target"),
    [
        ("refs/tags/v5.0.0", "dronecode/qgroundcontrol"),
        ("refs/heads/master", "ghcr.io/mavlink/qgroundcontrol"),
        ("refs/heads/Stable_V4.4", "ghcr.io/mavlink/qgroundcontrol"),
        ("refs/heads/feature-x", ""),
    ],
)
def test_upstream_pushes_publish_branches_to_ghcr_and_release_tags_to_docker_hub(
    ref: str, target: str
) -> None:
    assert resolve_push_target("push", UPSTREAM, ref) == target


@pytest.mark.parametrize("ref", ["refs/tags/v5.0.0", "refs/heads/master", "refs/heads/Stable_V4.4"])
def test_forks_never_push(ref: str) -> None:
    assert resolve_push_target("push", "someuser/qgroundcontrol", ref) == ""


@pytest.mark.parametrize("event_name", ["pull_request", "workflow_dispatch", "merge_group"])
def test_other_events_never_push(event_name: str) -> None:
    for ref in ("refs/tags/v5.0.0", "refs/heads/master"):
        assert resolve_push_target(event_name, UPSTREAM, ref) == ""
