"""Tests for qgc_tools/compiler_cache.py."""

from __future__ import annotations

import json
import subprocess
from unittest.mock import patch

from qgc_tools import compiler_cache as mod


def test_ccache_facts() -> None:
    stats = {
        "direct_cache_hit": 100,
        "preprocessed_cache_hit": 20,
        "cache_miss": 30,
        "cache_size_kibibyte": 491520,
        "max_cache_size_kibibyte": 2097152,
        "cleanups_performed": 3,
    }
    assert mod.ccache_facts(stats) == [
        ("Compiler cache", "ccache: 120 of 150 (80.0%) hits (100 direct, 20 preprocessed)"),
        ("Compiler cache size", "480 MiB of 2.0 GiB, 3 LRU cleanups"),
        ("Compiler cache errors", None),
    ]


def test_ccache_facts_tolerate_missing_fields_and_report_errors() -> None:
    facts = dict(mod.ccache_facts({"missing_cache_file": 2, "internal_error": 1}))
    assert facts["Compiler cache"] == "ccache: 0 of 0 hits (0 direct, 0 preprocessed)"
    assert facts["Compiler cache size"] == "0 MiB, 0 LRU cleanups"
    assert facts["Compiler cache errors"] == "⚠️ 3"


def test_ccache_stats_tolerate_a_missing_tool_and_bad_output() -> None:
    with patch.object(mod.shutil, "which", return_value=None):
        assert mod.ccache_stats() is None

    def stats(output: str) -> object:
        result = subprocess.CompletedProcess(["ccache"], 0, output, "")
        with (
            patch.object(mod.shutil, "which", return_value="/usr/bin/ccache"),
            patch.object(mod, "run_captured", return_value=result),
        ):
            return mod.ccache_stats()

    assert stats(json.dumps({"cache_miss": 4})) == {"cache_miss": 4}
    assert stats("not json") is None
