"""Tests for tools/common/markdown.py."""

from __future__ import annotations

import pytest
from common.markdown import (
    code_span,
    escape_text,
    md_table,
)


def test_alignment_separators() -> None:
    out = md_table(["A", "B", "C"], [], align=["left", "right", "center"])
    assert out.splitlines()[1] == "| --- | ---: | :---: |"


def test_align_length_mismatch_raises() -> None:
    with pytest.raises(ValueError, match="align must match headers length"):
        md_table(["A", "B"], [], align=["left"])


def test_invalid_align_value_raises() -> None:
    with pytest.raises(ValueError, match="invalid align value"):
        md_table(["A"], [], align=["centre"])


def test_row_length_mismatch_raises() -> None:
    with pytest.raises(ValueError, match="row 1 has 1 cells; expected 2"):
        md_table(["A", "B"], [["1", "2"], ["3"]])


def test_crlf_flattened_to_br() -> None:
    assert "| a<br>b |" in md_table(["H"], [["a\r\nb"]])
    assert "\r" not in md_table(["H"], [["a\rb"]])


def test_code_span_outgrows_backticks_and_flattens_lines() -> None:
    assert code_span("plain") == "`plain`"
    assert code_span("a `b` c") == "``a `b` c``"
    assert code_span("`edge`") == "`` `edge` ``"
    assert code_span("two\nlines") == "`two lines`"


def test_escape_text_neutralizes_markup_links_and_mentions() -> None:
    assert escape_text("Test + Coverage linux_gcc_64") == "Test + Coverage linux\\_gcc\\_64"
    assert escape_text("<img src=x> & [x](y) @user\n#1") == (
        "&lt;img src=x&gt; &amp; \\[x\\]\\(y\\) @\u200buser \\#1"
    )


def test_escape_text_can_break_bare_url_autolinks() -> None:
    assert escape_text("see https://x.io or WWW.y.io", break_urls=True) == (
        "see https:\u200b//x.io or WWW\u200b.y.io"
    )


def test_markdown_cells_keep_their_escapes() -> None:
    assert md_table(["H"], [[escape_text("a_b|c")]], markdown=True) == (
        "| H |\n| --- |\n| a\\_b\\\\|c |"
    )
