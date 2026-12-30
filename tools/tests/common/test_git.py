"""Tests for tools/common/git.py."""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from common.git import ZERO_SHA, pr_diff_refs, pull_request_changes

from .._helpers import commit_files, git, pr_merge_checkout

if TYPE_CHECKING:
    from pathlib import Path

    from .._helpers import PrMerge


@pytest.fixture
def pr_merge(tmp_path: Path, isolated_git: None) -> PrMerge:
    return pr_merge_checkout(
        tmp_path,
        base={"a.txt": "base\n"},
        newer_base={"a.txt": "newer base\n", "base.txt": "base only\n"},
        pr={"pr.txt": "pr\n"},
    )


def test_older_base_sha_would_include_newer_base_changes(pr_merge: PrMerge) -> None:
    changed = git(pr_merge.full, "diff", "--name-only", f"{pr_merge.fork_point}...HEAD")
    assert changed.splitlines() == ["a.txt", "base.txt", "pr.txt"]


def test_changed_lines_follow_moves(
    tmp_path: Path, isolated_git: None, monkeypatch: pytest.MonkeyPatch
) -> None:
    git(tmp_path, "init", "-q")
    original = "first line\nsecond line\nthird line\nfourth line\n"
    base = commit_files(tmp_path, {"a.cc": original, "b.cc": "unchanged\n"}, "base")
    git(tmp_path, "mv", "a.cc", "moved a.cc")
    git(tmp_path, "mv", "b.cc", "moved b.cc")
    head = commit_files(tmp_path, {"moved a.cc": original.replace("second", "changed")}, "move")
    monkeypatch.setenv("PR_BASE_SHA", base)
    monkeypatch.setenv("PR_HEAD_SHA", head)
    assert pull_request_changes({"moved a.cc", "moved b.cc"}, cwd=tmp_path) == {
        "moved a.cc": [(2, 2)],
        "moved b.cc": [],
    }


@pytest.mark.parametrize(
    ("base", "reason"),
    [
        (ZERO_SHA, "New branch push"),
        (None, "Default branch not available"),
        ("missing-base", "No merge base of missing-base and HEAD in the fetched history"),
    ],
)
def test_unusable_bases_select_everything(
    pr_merge: PrMerge, capsys: pytest.CaptureFixture[str], base: str | None, reason: str
) -> None:
    git(pr_merge.full, "branch", "-q", "-m", "master", "topic")
    assert pr_diff_refs(base, cwd=pr_merge.full) is None
    assert capsys.readouterr().err == f"{reason}; checking everything\n"
