"""Tests for windows_matrix.py."""

from __future__ import annotations

from ci.planning.windows_matrix import AMD64_JOB, ARM64_CROSS_JOB, ARM64_JOB, build_matrix

from ..._helpers import evaluate_expression, get_steps, load_workflow


def test_pull_requests_skip_only_the_leg_that_publishes_nothing() -> None:
    assert build_matrix(is_pr=False) == [AMD64_JOB, ARM64_JOB, ARM64_CROSS_JOB]
    steps = get_steps(load_workflow("windows.yml"), "build")
    (upload,) = (step for step in steps if step["name"] == "Attest and Upload")
    published = [
        leg
        for leg in build_matrix(is_pr=False)
        if evaluate_expression(upload["with"]["publish"], {"matrix": leg}) is True
    ]
    assert build_matrix(is_pr=True) == published
