"""Dev Container workflow contracts: what triggers it, when it publishes, and what the editor reuses."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess

import pytest

from ..._helpers import REPO_ROOT, evaluate_expression, get_step, load_workflow, read_github_file
from .._workflows import path_filter_covers

WORKFLOW = load_workflow("devcontainer.yml")
BUILD = WORKFLOW["jobs"]["build"]["steps"]
SCAN_FILES = (
    ".github/actions/scan-image/action.yml",
    "tools/ci/security/install_anchore_tool.py",
    ".github/build-config.json",
)
DOCKERFILE = (REPO_ROOT / "deploy/docker/Dockerfile").read_text(encoding="utf-8")


def _image_sources() -> list[str]:
    """Repository paths the Dockerfile copies into the stages the devcontainer target builds on."""
    sources = []
    for stage in re.split(r"^FROM ", DOCKERFILE, flags=re.MULTILINE):
        name = stage.split("\n", 1)[0].split(" AS ")[-1].strip()
        if name not in {"base", "linux"} and not name.startswith("devcontainer"):
            continue
        for line in re.findall(r"^COPY (?!--from=)(.+)$", stage, re.MULTILINE):
            sources += [word for word in line.split() if not word.startswith("--")][:-1]
    return sources


def test_image_inputs_trigger_builds() -> None:
    paths = WORKFLOW["on"]["push"]["paths"]
    sources = _image_sources()
    assert sources
    for source in [
        *sources,
        ".devcontainer/devcontainer.json",
        ".dockerignore",
        ".github/workflows/devcontainer.yml",
        *SCAN_FILES,
    ]:
        assert path_filter_covers(source, paths), (
            f"{source} changes the image but does not trigger devcontainer.yml"
        )


def test_only_upstream_master_and_release_tags_publish() -> None:
    (policy,) = (step for step in BUILD if "PUBLISH" in (step.get("env") or {}))
    publish = policy["env"]["PUBLISH"]

    def decides(event: str, ref: str, repository: str = "mavlink/qgroundcontrol") -> bool:
        context = {"github": {"event_name": event, "ref": ref, "repository": repository}}
        # startsWith is the only function call; resolve it for the evaluator.
        expression = publish.replace(
            "startsWith(github.ref, 'refs/tags/v')", str(ref.startswith("refs/tags/v")).lower()
        )
        return evaluate_expression(expression, context) is True

    assert decides("push", "refs/heads/master")
    assert decides("push", "refs/tags/v5.1.0")
    assert not decides("pull_request", "refs/pull/1/merge")
    assert not decides("workflow_dispatch", "refs/heads/master")
    assert not decides("push", "refs/heads/Stable_V5.0")
    assert not decides("push", "refs/heads/master", repository="fork/qgroundcontrol")


@pytest.mark.skipif(shutil.which("jq") is None, reason="needs jq")
@pytest.mark.parametrize(
    ("event", "changed", "scans"),
    [
        ("pull_request", {"README.md": "new"}, "false"),
        ("pull_request", {SCAN_FILES[0]: "new"}, "true"),
        ("pull_request", {SCAN_FILES[1]: "new"}, "true"),
        ("pull_request", {SCAN_FILES[2]: '{"tools": {"grype": 2, "syft": 1}}'}, "true"),
        ("pull_request", {SCAN_FILES[2]: '{"tools": {"grype": 1, "syft": 2}}'}, "true"),
        (
            "pull_request",
            {SCAN_FILES[2]: '{"tools": {"grype": 1, "syft": 1, "ccache": 2}}'},
            "false",
        ),
        ("push", {"README.md": "new"}, "true"),
        ("workflow_dispatch", {"README.md": "new"}, "true"),
    ],
)
def test_pull_requests_scan_the_image_only_when_they_change_the_scan(
    tmp_path, event, changed, scans
) -> None:
    def git(*arguments: str) -> None:
        identity = ("-c", "user.name=t", "-c", "user.email=t@example.com")
        subprocess.run(["git", *identity, *arguments], cwd=tmp_path, check=True)

    git("init", "-q")
    pins = '{"tools": {"grype": 1, "syft": 1}}'
    for files in (
        {"README.md": "", SCAN_FILES[0]: "", SCAN_FILES[1]: "", SCAN_FILES[2]: pins},
        changed,
    ):
        for name, text in files.items():
            path = tmp_path / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        git("add", "-A")
        git("commit", "-q", "--no-verify", "-m", "commit")

    output = tmp_path / "output"
    subprocess.run(
        ["bash", "-eo", "pipefail", "-c", get_step(BUILD, "scan")["run"]],
        cwd=tmp_path,
        env={**os.environ, "GITHUB_EVENT_NAME": event, "GITHUB_OUTPUT": str(output)},
        check=True,
    )
    assert read_github_file(output) == {"scan": scans}


def test_devcontainer_reuses_the_published_image_as_a_cache() -> None:
    build = json.loads((REPO_ROOT / ".devcontainer/devcontainer.json").read_text())["build"]
    assert build["cacheFrom"] == f"{WORKFLOW['env']['IMAGE']}:latest"
    targets = {step["with"]["target"] for step in BUILD if "target" in (step.get("with") or {})}
    assert targets == {build["target"]}
