"""Tests for cache_plan.py."""

from __future__ import annotations

import json
from dataclasses import replace
from typing import TYPE_CHECKING

import pytest
from ci.cache.build_cache_artifact import artifact_name
from ci.cache.cache_plan import (
    CacheInputs,
    compiler_cache_tool,
    determine_cache_scope,
    main,
    plan_caches,
    read_max_size,
    save_policy,
    scoped_save_policy,
)
from ci.cache.cpm_helper import compute_gstreamer_fingerprint
from qgc_tools.configure_inputs import compute_cpm_fingerprint

from ..._helpers import read_github_file

pytestmark = pytest.mark.windows

if TYPE_CHECKING:
    from pathlib import Path

    from ci.cache.cache_plan import CachePlan

CCACHE_HASH = "c" * 64
MOC_HASH = "m" * 64
GST_FILES_HASH = "g" * 64
BASE = CacheInputs(
    host="linux",
    target="linux_gcc_64",
    build_type="Release",
    event="push",
    ref_name="master",
    run_id="7",
    run_attempt="1",
    ccache_hash=CCACHE_HASH,
    moccache_hash=MOC_HASH,
    gst_files_hash=GST_FILES_HASH,
)


@pytest.fixture
def workspace(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    root = tmp_path / "workspace"
    (root / "tools/configs").mkdir(parents=True)
    (root / "tools/configs/ccache.conf").write_text("max_size = 5G\n")
    (root / ".github").mkdir()
    config = {"qt": {"version": "6.10"}, "gstreamer": {"version": {"sdk": "1.28.4"}}}
    (root / ".github/build-config.json").write_text(json.dumps(config))
    (root / "CMakeLists.txt").write_text("CPMAddPackage(NAME dependency)\n")
    monkeypatch.setenv("GITHUB_WORKSPACE", str(root))
    monkeypatch.setenv("RUNNER_ARCH", "X64")
    return root


def plan(workspace: Path, **changes: str) -> CachePlan:
    return plan_caches(replace(BASE, **changes), workspace)


def restore_keys(value: str) -> list[str]:
    return value.split("\n")


def test_pull_request_keys_match_the_previous_action(workspace) -> None:
    result = plan(workspace, event="pull_request", ref_name="42/merge", pr_number="42")
    fingerprint = compute_cpm_fingerprint(workspace.resolve())
    ccache = "ccache-linux-linux_gcc_64-Release"
    moc = "moccache-linux-linux_gcc_64"
    cpm = "cpm-sources-v3-linux-linux_gcc_64"
    checks = "configure-checks-v1-linux-linux_gcc_64-Release-pr-42-"

    assert result.outputs == {
        "ccache_key": f"{ccache}-pr-42-{CCACHE_HASH}-7-1",
        "ccache_restore_keys": "\n".join(
            [
                f"{ccache}-pr-42-{CCACHE_HASH}-",
                f"{ccache}-pr-42-",
                f"{ccache}-pr-42-",
                f"{ccache}-shared-",
                f"{ccache}-shared-",
            ]
        ),
        "moccache_key": f"{moc}-pr-42-Release-{MOC_HASH}-7-1",
        "moccache_restore_keys": "\n".join(
            [
                f"{moc}-pr-42-Release-{MOC_HASH}-",
                f"{moc}-pr-42-Release-",
                f"{moc}-shared-Release-",
                f"{moc}-pr-42-",
                f"{moc}-shared-",
            ]
        ),
        "gst_mode": "",
        "check_results_key": f"{checks}7-1",
        "check_results_restore_keys": checks,
        "cpm_mode": "restore",
        "cpm_shared_probe": "true",
        "cpm_key": f"{cpm}-pr-42-{fingerprint}",
        "cpm_shared_key": f"{cpm}-shared-{fingerprint}",
        "cpm_restore_keys": "\n".join(
            [f"{cpm}-pr-42-", f"{cpm}-shared-", f"{cpm}-pr-42-", f"{cpm}-shared-"]
        ),
    }
    cpm_cache = (workspace / ".cache/CPM").resolve()
    assert result.env == {
        "CCACHE_DIR": f"{workspace.as_posix()}/.cache/ccache",
        "CCACHE_BASEDIR": workspace.as_posix(),
        "CCACHE_CONFIGPATH": f"{workspace.as_posix()}/tools/configs/ccache.conf",
        "CCACHE_MAXSIZE": "1G",
        "CCACHE_NOFILECLONE": "1",
        "QGC_CCACHE_EVICT_OLDER_THAN": "21600s",
        "CPM_SOURCE_CACHE": cpm_cache.as_posix(),
        "CPM_CACHE_PATH": ".cache/CPM",
        "QGC_BUILD_CACHE_ARTIFACT": "true",
        "QGC_BUILD_CACHE_ARTIFACT_NAME": artifact_name(f"{ccache}-pr-42", f"{moc}-pr-42-Release"),
        "QGC_BUILD_CACHE_SHARED_ARTIFACT": artifact_name(
            f"{ccache}-shared", f"{moc}-shared-Release"
        ),
        "MOCCACHE_STATS": "1",
        # Saved as a snapshot, never in GitHub's size-limited cache.
        "QGC_SAVE_BUILD_CACHE": "true",
        "QGC_CCACHE_KEY": "",
        "QGC_MOCCACHE_KEY": "",
        "QGC_PR_CACHE_SAVE_MIN_MISSES": "20",
        "QGC_COMPILER_CACHE_TOOL": "ccache",
        "QGC_CHECK_RESULT_CACHE_DIR": f"{workspace.as_posix()}/.cache/ccache/qgc-configure-checks",
        "QGC_CHECK_RESULT_CACHE_SALT": f"cpm={fingerprint},image=",
        "QGC_CHECK_RESULTS_KEY": f"{checks}7-1",
    }
    assert (workspace / ".cache/ccache").is_dir()
    assert cpm_cache.is_dir()


def test_variant_and_suffix_keys_match_the_previous_action(workspace) -> None:
    result = plan(workspace, build_type="Debug", variant="custom", key_suffix="custom-debug")
    fingerprint = compute_cpm_fingerprint(workspace.resolve())
    ccache = "ccache-linux-linux_gcc_64-Debug-custom"
    moc = "moccache-linux-linux_gcc_64-shared"
    cpm = "cpm-sources-v3-linux-linux_gcc_64"

    assert result.outputs["ccache_key"] == f"{ccache}-custom-debug-shared-{CCACHE_HASH}-7-1"
    assert restore_keys(result.outputs["ccache_restore_keys"]) == [
        f"{ccache}-custom-debug-shared-{CCACHE_HASH}-",
        f"{ccache}-custom-debug-shared-",
        f"{ccache}-shared-",
        f"{ccache}-custom-debug-shared-",
        f"{ccache}-shared-",
        "ccache-linux-linux_gcc_64-Debug-shared-",
    ]
    assert result.outputs["moccache_key"] == f"{moc}-Debug-custom-custom-debug-{MOC_HASH}-7-1"
    assert result.outputs["cpm_key"] == f"{cpm}-custom-debug-shared-{fingerprint}"
    assert restore_keys(result.outputs["cpm_restore_keys"]) == [
        f"{cpm}-custom-debug-shared-",
        f"{cpm}-custom-debug-shared-",
        f"{cpm}-shared-",
        f"{cpm}-shared-",
    ]
    assert result.env["CCACHE_MAXSIZE"] == "2G"
    own = artifact_name(f"{ccache}-custom-debug-shared", f"{moc}-Debug-custom-custom-debug")
    assert result.env["QGC_BUILD_CACHE_ARTIFACT_NAME"] == own
    assert result.env["QGC_BUILD_CACHE_SHARED_ARTIFACT"] == own


def test_windows_release_on_s3_saves_sdk_and_scoped_snapshots(workspace) -> None:
    result = plan(
        workspace,
        host="windows",
        target="win64_msvc2022_64",
        event="push",
        ref_name="feature/x",
        backend="s3",
    )
    gst = compute_gstreamer_fingerprint(workspace.resolve())

    assert result.outputs["moccache_key"].startswith(
        "moccache-windows-win64_msvc2022_64-branch-feature-x-"
    )
    assert result.outputs["gst_mode"] == "save"
    assert result.outputs["gst_key"] == (
        f"gst-sdk-v1-windows-win64_msvc2022_64-{gst}-{GST_FILES_HASH}"
    )
    assert result.outputs["cpm_mode"] == "save"
    assert result.outputs["cpm_shared_probe"] == "true"
    assert result.env["CCACHE_MAXSIZE"] == "5G"
    assert result.env["QGC_BUILD_CACHE_ARTIFACT"] == "false"
    assert result.env["QGC_SAVE_BUILD_CACHE"] == "true"


@pytest.mark.parametrize(
    ("event", "backend", "requested", "scoped_save"),
    [
        ("pull_request", "github", "auto", "false"),
        ("pull_request", "", "auto", "false"),
        ("pull_request", "s3", "auto", "true"),
        ("push", "github", "auto", "true"),
        ("pull_request", "github", "true", "true"),
        ("pull_request_target", "s3", "auto", "false"),
        ("merge_group", "github", "auto", "false"),
        ("merge_group", "s3", "auto", "false"),
        ("merge_group", "s3", "true", "true"),
    ],
)
def test_scoped_caches_are_restore_only_for_github_prs_and_merge_queues(
    event, backend, requested, scoped_save
) -> None:
    save = save_policy(requested, event)
    assert scoped_save_policy(requested, save, event, backend) == scoped_save


@pytest.mark.parametrize(
    ("changes", "gst_mode", "cpm_mode", "probe"),
    [
        ({}, "", "save", "false"),
        ({"build_type": "Debug"}, "", "restore", "false"),
        ({"event": "pull_request", "pr_number": "1"}, "", "restore", "true"),
        ({"event": "pull_request", "pr_number": "1", "backend": "s3"}, "", "save", "true"),
        ({"event": "pull_request_target"}, "", "restore", "false"),
        ({"save_cache": "false", "ref_name": "feature"}, "", "restore", "false"),
        ({"target": "android"}, "save", "save", "false"),
        ({"target": "ios", "build_type": "Debug"}, "restore", "restore", "false"),
        ({"host": "mac", "target": "clang_64"}, "save", "save", "false"),
        (
            {"host": "mac", "target": "clang_64", "build_type": "Debug"},
            "restore",
            "restore",
            "false",
        ),
        ({"target": "win64_msvc2022_arm64", "event": "pull_request"}, "restore", "restore", "true"),
        (
            {"target": "win64_msvc2022_arm64", "event": "pull_request", "backend": "s3"},
            "save",
            "save",
            "true",
        ),
        (
            {"target": "android", "event": "merge_group", "ref_name": "gh-readonly-queue/master"},
            "restore",
            "restore",
            "true",
        ),
        (
            {"target": "Android", "build_type": "release", "save_cache": "True"},
            "save",
            "save",
            "false",
        ),
    ],
)
def test_dependency_cache_modes(workspace, changes, gst_mode, cpm_mode, probe) -> None:
    outputs = plan(workspace, **changes).outputs
    assert (outputs["gst_mode"], outputs["cpm_mode"], outputs["cpm_shared_probe"]) == (
        gst_mode,
        cpm_mode,
        probe,
    )
    assert ("gst_key" in outputs) == bool(gst_mode)
    assert ("cpm_key" in outputs) == bool(cpm_mode)


@pytest.mark.parametrize(
    ("backend", "event", "host", "build_type", "variant", "expected"),
    [
        ("", "push", "linux", "Release", "", "1G"),
        ("github", "pull_request", "linux", "Debug", "coverage", "3G"),
        ("github", "pull_request", "linux", "Debug", "sanitizers", "3G"),
        ("github", "pull_request", "windows", "Release", "", "3G"),
        ("github", "push", "mac", "Release", "", "2G"),
        ("s3", "push", "linux", "Release", "", "5G"),
        ("s3", "pull_request", "windows", "Release", "", "5G"),
    ],
)
def test_compiler_limit_follows_resolved_backend(
    workspace, backend, event, host, build_type, variant, expected
) -> None:
    env = plan(
        workspace, backend=backend, event=event, host=host, build_type=build_type, variant=variant
    ).env
    assert env["CCACHE_MAXSIZE"] == expected


@pytest.mark.parametrize(
    ("content", "expected"),
    [
        ("max_size = 5G\n", "5G"),
        ("  max_size=10G  \ncompiler_check = content\n", "10G"),
        ("# max_size = 9G\ncompression_level = 5\n", "2G"),
        ("max_size =\n", "2G"),
    ],
)
def test_read_max_size(tmp_path, content, expected) -> None:
    config = tmp_path / "ccache.conf"
    config.write_text(content)
    assert read_max_size(config) == expected


def test_missing_ccache_conf_uses_default_max_size(tmp_path, capsys) -> None:
    assert read_max_size(tmp_path / "missing.conf") == "2G"
    assert "using default max_size" in capsys.readouterr().err


@pytest.mark.parametrize(
    ("event", "ref", "pr", "scope"),
    [
        ("pull_request", "feature/test", "42", "pr-42"),
        ("pull_request", "feature/test", "", "pr-unknown"),
        ("push", "feature/test", "", "branch-feature-test"),
        ("push", "master", "", "shared"),
        ("schedule", "master", "", "shared"),
        ("workflow_dispatch", "master", "", "shared"),
        ("workflow_dispatch", "feature/test", "", "manual-feature-test"),
        ("pull_request_target", "master", "42", "pull_request_target-master"),
    ],
)
def test_cache_scope(event, ref, pr, scope) -> None:
    # Only default-branch pushes, schedules and dispatches populate the shared baseline.
    assert determine_cache_scope(event, ref, pr) == scope


@pytest.mark.parametrize(
    ("backend", "event", "enabled"),
    [
        ("github", "pull_request", "true"),
        ("github", "workflow_dispatch", "true"),
        ("github", "merge_group", "false"),
        ("github", "pull_request_target", "false"),
        ("s3", "push", "false"),
    ],
)
def test_artifact_snapshots_follow_backend_and_event(workspace, backend, event, enabled) -> None:
    env = plan(workspace, backend=backend, event=event).env
    assert env["QGC_BUILD_CACHE_ARTIFACT"] == enabled


@pytest.mark.parametrize(
    ("changes", "save", "fallback"),
    [
        ({"backend": "github"}, "true", False),
        ({"backend": "github", "save_cache": "false"}, "false", True),
        # An explicit request keeps the dependency-cache fallback, and S3 has no size limit.
        ({"backend": "github", "save_cache": "true"}, "true", True),
        ({"backend": "s3"}, "true", True),
        ({"backend": "github", "event": "pull_request_target"}, "false", True),
        ({"backend": "github", "event": "merge_group"}, "false", True),
    ],
)
def test_a_github_pr_saves_only_a_snapshot(workspace, changes, save, fallback) -> None:
    result = plan(workspace, **{"event": "pull_request", "pr_number": "42", **changes})

    assert result.env["QGC_SAVE_BUILD_CACHE"] == save
    for name in ("ccache_key", "moccache_key"):
        assert result.outputs[name]  # Still restored.
        assert result.env[f"QGC_{name.upper()}"] == (result.outputs[name] if fallback else "")
    if not fallback:
        # The dependency caches stay restore-only.
        assert result.outputs["cpm_mode"] == "restore"


SCCACHE = {"compiler_cache": "sccache", "sccache_bucket": "runs-on-cache"}
RELEASE_TAG = {"ref_type": "tag", "ref_name": "v5.1.5"}
COMPILER_AND_MOC_KEYS = (
    "ccache_key",
    "ccache_restore_keys",
    "moccache_key",
    "moccache_restore_keys",
)


@pytest.mark.parametrize(
    "changes",
    [
        {},
        {"backend": "s3"},
        # A dispatch on the tag bypasses the workflows' tag filter and builds the same packages.
        {"event": "workflow_dispatch"},
        {"host": "windows", "target": "win64_msvc2022_64"},
        {"build_type": "Debug", "variant": "coverage"},
        SCCACHE,
    ],
)
def test_release_tag_compiles_without_a_compiler_or_moc_cache(workspace, changes, capsys) -> None:
    release = plan(workspace, **RELEASE_TAG, **changes)
    branch = plan(workspace, **{**RELEASE_TAG, **changes, "ref_type": "branch"})

    assert not any(release.outputs[name] for name in COMPILER_AND_MOC_KEYS)
    assert {
        "QGC_BUILD_CACHE_ARTIFACT": "false",
        "QGC_SAVE_BUILD_CACHE": "false",
        "QGC_CCACHE_KEY": "",
        "QGC_MOCCACHE_KEY": "",
        "CCACHE_DISABLE": "1",
        "MOCCACHE_DISABLE": "1",
        "QGC_COMPILER_CACHE_TOOL": "ccache",
        "CCACHE_DIR": f"{workspace.as_posix()}/.cache/ccache",
    }.items() <= release.env.items()
    # Neither the shared sccache prefix nor saved configure-check results reach a release.
    assert not [name for name in release.env if name.startswith(("SCCACHE_", "QGC_CHECK_RESULT_"))]
    assert "::warning::" not in capsys.readouterr().out
    # The fingerprint-keyed source caches are planned as for a branch of the same name.
    for name in set(branch.outputs) - set(COMPILER_AND_MOC_KEYS):
        assert release.outputs[name] == branch.outputs[name], name


def test_release_tag_discards_cache_directories_left_in_the_workspace(workspace) -> None:
    for leftover in (".cache/ccache/0/1/object", ".cache/moccache/entry/moc.cpp"):
        (workspace / leftover).parent.mkdir(parents=True)
        (workspace / leftover).write_text("from an earlier job")
    (workspace / ".cache/CPM/package").mkdir(parents=True)

    plan(workspace)
    assert (workspace / ".cache/ccache/0/1/object").is_file()
    assert (workspace / ".cache/moccache/entry/moc.cpp").is_file()

    plan(workspace, **RELEASE_TAG)
    # A container build reads the mounted directory, whatever environment it is started with.
    assert list((workspace / ".cache/ccache").iterdir()) == []
    assert not (workspace / ".cache/moccache").exists()
    assert (workspace / ".cache/CPM/package").is_dir()


@pytest.mark.parametrize(
    ("changes", "save"),
    [
        # A version marker on master is a tag, but not a release.
        ({"ref_type": "tag", "ref_name": "v5.2.0-dev"}, "true"),
        ({"ref_type": "tag", "ref_name": "v5.1"}, "true"),
        ({"ref_type": "branch", "ref_name": "master"}, "true"),
        ({"ref_type": "branch", "ref_name": "Stable_V5.1"}, "true"),
        # A branch may have a release tag's name.
        ({"ref_type": "branch", "ref_name": "v5.1.5"}, "true"),
        (
            {
                "ref_type": "branch",
                "event": "pull_request",
                "ref_name": "42/merge",
                "pr_number": "42",
            },
            "true",
        ),
    ],
)
def test_other_refs_keep_their_compiler_and_moc_caches(workspace, changes, save) -> None:
    result = plan(workspace, **changes)

    # The ref type decides nothing for them, so they plan as before it was read.
    assert result == plan(workspace, **{**changes, "ref_type": ""})
    assert all(result.outputs[name] for name in COMPILER_AND_MOC_KEYS)
    assert result.env["QGC_BUILD_CACHE_ARTIFACT"] == "true"
    assert result.env["QGC_SAVE_BUILD_CACHE"] == save
    assert not {"CCACHE_DISABLE", "MOCCACHE_DISABLE"} & result.env.keys()
    assert "QGC_CHECK_RESULT_CACHE_DIR" in result.env


def test_sccache_pilot_replaces_the_ccache_archive(workspace, tmp_path) -> None:
    result = plan(workspace, backend="github", runner_temp=str(tmp_path / "temp"), **SCCACHE)
    assert not (workspace / ".cache/ccache").exists()
    ccache = plan(workspace, backend="github")

    assert result.outputs["ccache_key"] == result.outputs["ccache_restore_keys"] == ""
    for name in ("moccache_key", "moccache_restore_keys", "cpm_mode", "cpm_key"):
        assert result.outputs[name] == ccache.outputs[name]
    assert not [name for name in result.env if name.startswith("CCACHE_")]
    # Check results ride in the ccache archive, which the pilot neither restores nor saves.
    assert not [name for name in result.env if name.startswith("QGC_CHECK_RESULT_CACHE_")]
    assert {
        "QGC_COMPILER_CACHE_TOOL": "sccache",
        "QGC_CCACHE_KEY": "",
        "QGC_MOCCACHE_KEY": ccache.env["QGC_MOCCACHE_KEY"],
        "QGC_SAVE_BUILD_CACHE": "true",
        # The workflow artifact bundles a ccache directory; moc output uses the dependency cache.
        "QGC_BUILD_CACHE_ARTIFACT": "false",
        "SCCACHE_BASEDIRS": workspace.as_posix(),
        "SCCACHE_IDLE_TIMEOUT": "0",
        "SCCACHE_ERROR_LOG": (tmp_path / "temp/sccache.log").as_posix(),
        "SCCACHE_LOG": "warn",
        "SCCACHE_S3_RW_MODE": "READ_WRITE",
    }.items() <= result.env.items()
    assert ccache.env["QGC_COMPILER_CACHE_TOOL"] == "ccache"


@pytest.mark.parametrize(
    "changes",
    [
        {},
        {"event": "merge_group"},
        {"event": "pull_request", "compiler_cache": "sccache", "sccache_bucket": "bucket"},
    ],
)
def test_only_a_pull_request_keeps_check_results_on_their_own(workspace, changes) -> None:
    result = plan(workspace, **changes)
    assert result.outputs["check_results_key"] == ""
    assert result.env["QGC_CHECK_RESULTS_KEY"] == ""


def test_a_job_that_saves_no_cache_restores_another_jobs_check_results(workspace) -> None:
    saving = plan(workspace, event="pull_request", pr_number="42")
    other = plan(workspace, event="pull_request", pr_number="42", save_cache="false")
    for name in ("check_results_key", "check_results_restore_keys"):
        assert other.outputs[name] == saving.outputs[name] != ""
    assert saving.env["QGC_CHECK_RESULTS_KEY"] == saving.outputs["check_results_key"]
    assert other.env["QGC_CHECK_RESULTS_KEY"] == ""


@pytest.mark.parametrize(
    ("env", "image"),
    [
        ({"ImageOS": "macos15", "ImageVersion": "20260907.0337"}, "macos15-20260907.0337"),
        ({"RUNS_ON_AMI_ID": "ami-0314e14b251e7b7ab"}, "ami-0314e14b251e7b7ab"),
        ({}, ""),
    ],
)
def test_runner_image_salts_reused_check_results(workspace, env, image) -> None:
    inputs = CacheInputs.from_env(env)
    assert inputs.runner_image == image

    salt = plan(workspace, runner_image=image).env["QGC_CHECK_RESULT_CACHE_SALT"]
    assert salt == f"cpm={compute_cpm_fingerprint(workspace.resolve())},image={image}"


@pytest.mark.parametrize(
    ("changes", "mode"),
    [
        ({}, "READ_WRITE"),
        ({"event": "workflow_dispatch", "ref_name": "feature"}, "READ_WRITE"),
        ({"event": "merge_group", "ref_name": "gh-readonly-queue/master/pr-1"}, "READ_WRITE"),
        ({"event": "pull_request", "pr_number": "1", "backend": "s3"}, "READ_ONLY"),
        ({"event": "pull_request", "pr_number": "1", "save_cache": "true"}, "READ_ONLY"),
        ({"event": "pull_request_target", "save_cache": "true"}, "READ_ONLY"),
        ({"save_cache": "false"}, "READ_ONLY"),
    ],
)
def test_only_trusted_events_write_the_shared_sccache_prefix(workspace, changes, mode) -> None:
    assert plan(workspace, **SCCACHE, **changes).env["SCCACHE_S3_RW_MODE"] == mode


@pytest.mark.parametrize(
    ("requested", "bucket", "tool", "warned"),
    [
        ("sccache", "bucket", "sccache", False),
        (" SCCache ", "bucket", "sccache", False),
        ("sccache", "", "ccache", True),
        ("", "bucket", "ccache", False),
        ("ccache", "bucket", "ccache", False),
        ("distcc", "bucket", "ccache", False),
    ],
)
def test_compiler_cache_tool(requested, bucket, tool, warned, capsys) -> None:
    assert compiler_cache_tool(requested, bucket) == tool
    assert ("::warning::" in capsys.readouterr().out) is warned


@pytest.mark.usefixtures("gh_output")
def test_main_rejects_multiline_environment_values(workspace, monkeypatch, gh_env) -> None:
    monkeypatch.setenv("INPUT_KEY_SUFFIX", "leg\nQGC_SAVE_BUILD_CACHE=true")

    with pytest.raises(ValueError, match="single line"):
        main([])

    assert gh_env.read_text() == ""


def test_main_exports_outputs_and_environment(workspace, monkeypatch, gh_output, gh_env) -> None:
    for name, value in {
        "INPUT_HOST": "mac",
        "INPUT_TARGET": "ios",
        "INPUT_BUILD_TYPE": "Debug",
        "INPUT_KEY_SUFFIX": "simulator",
        "INPUT_SAVE_CACHE": "auto",
        "PR_NUMBER": "9",
        "GITHUB_EVENT_NAME": "pull_request",
        "GITHUB_REF_NAME": "9/merge",
        "GITHUB_RUN_ID": "11",
        "GITHUB_RUN_ATTEMPT": "3",
        "QGC_ACTIONS_CACHE_BACKEND": "s3",
        "COMPILER_CACHE_HASH": CCACHE_HASH,
        "MOC_CACHE_HASH": MOC_HASH,
        "GST_SDK_FILES_HASH": GST_FILES_HASH,
    }.items():
        monkeypatch.setenv(name, value)

    assert main([]) == 0

    outputs = read_github_file(gh_output)
    ccache = "ccache-mac-ios-Debug"
    assert outputs["ccache_key"] == f"{ccache}-simulator-pr-9-{CCACHE_HASH}-11-3"
    assert restore_keys(outputs["ccache_restore_keys"])[-2:] == [
        f"{ccache}-simulator-shared-",
        f"{ccache}-shared-",
    ]
    assert (outputs["gst_mode"], outputs["cpm_mode"]) == ("restore", "restore")
    exported = read_github_file(gh_env)
    assert exported["QGC_SAVE_BUILD_CACHE"] == "true"
    assert exported["QGC_CCACHE_KEY"] == f"{ccache}-simulator-pr-9-{CCACHE_HASH}-11-3"
    assert exported["CPM_CACHE_PATH"] == ".cache/CPM"
    assert exported["MOCCACHE_STATS"] == "1"


def test_main_reads_the_release_tag_from_the_job_environment(
    workspace, monkeypatch, gh_output, gh_env
) -> None:
    for name, value in {
        "INPUT_HOST": "linux",
        "INPUT_TARGET": "linux_gcc_64",
        "INPUT_BUILD_TYPE": "Release",
        "GITHUB_EVENT_NAME": "push",
        "GITHUB_REF_TYPE": "tag",
        "GITHUB_REF_NAME": "v5.1.5",
        "COMPILER_CACHE_HASH": CCACHE_HASH,
        "MOC_CACHE_HASH": MOC_HASH,
    }.items():
        monkeypatch.setenv(name, value)

    assert main([]) == 0

    outputs = read_github_file(gh_output)
    assert not any(outputs[name] for name in COMPILER_AND_MOC_KEYS)
    assert outputs["cpm_mode"] == "save"
    exported = read_github_file(gh_env)
    assert (exported["CCACHE_DISABLE"], exported["MOCCACHE_DISABLE"]) == ("1", "1")
    assert exported["QGC_SAVE_BUILD_CACHE"] == "false"


def test_main_selects_sccache_from_the_job_environment(
    workspace, monkeypatch, gh_output, gh_env
) -> None:
    for name, value in {
        "INPUT_HOST": "linux",
        "INPUT_TARGET": "linux_gcc_64",
        "INPUT_BUILD_TYPE": "Release",
        "GITHUB_EVENT_NAME": "pull_request",
        "GITHUB_REF_NAME": "9/merge",
        "PR_NUMBER": "9",
        "QGC_ACTIONS_CACHE_BACKEND": "s3",
        "QGC_COMPILER_CACHE": "sccache",
        "SCCACHE_BUCKET": "runs-on-cache",
        "RUNNER_TEMP": str(workspace.parent / "temp"),
    }.items():
        monkeypatch.setenv(name, value)

    assert main([]) == 0

    assert read_github_file(gh_output)["ccache_key"] == ""
    exported = read_github_file(gh_env)
    assert exported["QGC_COMPILER_CACHE_TOOL"] == "sccache"
    assert exported["QGC_CCACHE_KEY"] == ""
    assert exported["SCCACHE_S3_RW_MODE"] == "READ_ONLY"
    assert exported["SCCACHE_ERROR_LOG"] == (workspace.parent / "temp/sccache.log").as_posix()
