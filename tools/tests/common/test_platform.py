"""Tests for tools/common/platform.py."""

from __future__ import annotations

import pytest
from common.platform import (
    normalize_arch,
)

pytestmark = pytest.mark.windows


def test_architecture_normalization() -> None:
    expected = {
        "x86_64": "x86_64",
        "amd64": "x86_64",
        "X64": "x86_64",
        "aarch64": "aarch64",
        "arm64": "aarch64",
        "ARM64": "aarch64",
    }
    for value, architecture in expected.items():
        assert normalize_arch(value) == architecture
    with pytest.raises(ValueError, match="Unsupported architecture"):
        normalize_arch("riscv64")
