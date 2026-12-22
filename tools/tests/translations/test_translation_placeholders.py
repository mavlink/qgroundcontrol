"""Exercise message-level translation checks and their lightweight CI wiring."""

from __future__ import annotations

import os
import subprocess
import sys
from typing import TYPE_CHECKING
from xml.sax.saxutils import escape

import pre_commit
import pytest
from common.xml import XMLParseError

from translations import check_placeholders as checker

from .._helpers import REPO_ROOT, commit_files, git, load_workflow, load_yaml, pr_merge_checkout

if TYPE_CHECKING:
    from pathlib import Path

SOURCE = "Switches to '%1' when you click Stop."
CATALOG = "translations/with spaces.ts"


def message(
    source: str = SOURCE,
    translation: str | None = "%1",
    *,
    status: str = "",
    forms: list[str] | None = None,
    comment: str = "",
    identifier: str = "",
    metadata: str = "",
) -> str:
    numerus = ' numerus="yes"' if forms is not None else ""
    identity = f' id="{identifier}"' if identifier else ""
    body = f"<source>{escape(source)}</source><comment>{escape(comment)}</comment>"
    if translation is not None:
        translated = (
            "".join(f"<numerusform>{escape(form)}</numerusform>" for form in forms)
            if forms is not None
            else escape(translation)
        )
        body += f'<translation type="{status}">{translated}</translation>'
    return f"<message{numerus}{identity}>{metadata}{body}</message>"


def catalog(*messages: str, context: str = "PIDTuning", language: str = "ko_KR") -> str:
    return (
        '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n'
        f'<TS version="2.1" language="{language}"><context><name>{context}</name>'
        f"{''.join(messages)}</context></TS>"
    )


def write_catalog(repo: Path, content: str, name: str = CATALOG) -> Path:
    path = repo / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")
    return path


def commit_fixture(repo: Path) -> str:
    return commit_files(repo, {}, "Fixture")


@pytest.fixture
def repo(git_repo: Path) -> Path:
    write_catalog(git_repo, catalog(message("Legacy %2", "historical defect"), message()))
    commit_fixture(git_repo)
    return git_repo


def check_xml(tmp_path: Path, content: str) -> list[str]:
    parsed = checker.parse_catalog(write_catalog(tmp_path, content))
    return [error for key, value in parsed.items() for error in checker.message_errors(key, value)]


@pytest.mark.parametrize(
    ("source", "translation", "diagnostic"),
    [
        (SOURCE, "% 1", "missing: '%1'; malformed: '% 1'"),
        (SOURCE, "Altitude mode", "missing: '%1'"),
        ("%1", "%2", "missing: '%1'; extra: '%2'"),
        ("no arguments", "%1", "extra: '%1'"),
        ("%1", "%1 %2", "extra: '%2'"),
        ("%L1", "%1", "missing: '%L1'; extra: '%1'"),
        ("%1", "%L1", "missing: '%1'; extra: '%L1'"),
        ("%Ln", "%n", "missing: '%Ln'; extra: '%n'"),
        ("%1", "   ", "missing: '%1'"),
        ("%1", "%0", "malformed: '%0'"),
        ("%1", "%01", "malformed: '%01'"),
        ("%10", "%100", "malformed: '%100'"),
        ("%L1", "%L 1", "malformed: '%L 1'"),
        ("%L1", "%l1", "malformed: '%l1'"),
        ("%1", "%1 % 2", "malformed: '% 2'"),
        ("%n", "%N", "malformed: '%N'"),
        ("%n", "% n", "malformed: '% n'"),
        ("%1", "%\u00a01", "malformed: '%\\xa01'"),
        ("%1", "%\uff11", "malformed: '%\uff11'"),
    ],
)
def test_mismatches(tmp_path: Path, source: str, translation: str, diagnostic: str) -> None:
    errors = check_xml(tmp_path, catalog(message(source, translation)))
    assert len(errors) == 1
    assert diagnostic in errors[0]


@pytest.mark.parametrize("status", ["", "unfinished"])
@pytest.mark.parametrize("translation", ["", None])
def test_empty_translation_fallback(tmp_path: Path, status: str, translation: str | None) -> None:
    assert check_xml(tmp_path, catalog(message(translation=translation, status=status))) == []


@pytest.mark.parametrize("status", ["obsolete", "vanished"])
def test_ignored_entries(tmp_path: Path, status: str) -> None:
    assert check_xml(tmp_path, catalog(message(translation="bad", status=status))) == []


def test_unfinished_empty_first_plural_omits_whole_message(tmp_path: Path) -> None:
    assert check_xml(tmp_path, catalog(message("%n", status="unfinished", forms=["", "bad"]))) == []


def test_finished_empty_first_plural_does_not_hide_later_form(tmp_path: Path) -> None:
    assert check_xml(tmp_path, catalog(message("%n", forms=["", "bad"]))) == [
        "plural form 2: missing: '%n'"
    ]


def test_top_level_id_based_message(tmp_path: Path) -> None:
    content = f"<TS>{message('%1', 'bad', identifier='mode')}</TS>"
    assert check_xml(tmp_path, content) == ["translation: missing: '%1'"]


def test_multiline_cdata_entities_and_byte_elements(tmp_path: Path) -> None:
    content = catalog(
        "<message><source><![CDATA[<b>%1</b>\n& %2]]></source>"
        '<translation>&lt;b&gt;%<byte value="x31"/>&lt;/b&gt;\n&amp; %2</translation></message>'
    )
    assert check_xml(tmp_path, content) == []


@pytest.mark.parametrize("plural", [False, True])
def test_length_variants(tmp_path: Path, plural: bool) -> None:
    variants = "<lengthvariant>%1 long</lengthvariant><lengthvariant>bad</lengthvariant>"
    if plural:
        translated = (
            f'<translation><numerusform variants="yes">{variants}</numerusform></translation>'
        )
    else:
        translated = f'<translation variants="yes">{variants}</translation>'
    content = catalog(
        f'<message numerus="{"yes" if plural else "no"}"><source>%1</source>{translated}</message>'
    )
    errors = check_xml(tmp_path, content)
    assert len(errors) == 1
    assert "length variant 2: missing: '%1'" in errors[0]


@pytest.mark.parametrize(
    "content",
    [
        "<TS>",
        "<root/>",
        "<TS><not-a-context/></TS>",
        "<TS><context><message/></context></TS>",
        catalog("<message><translation>%1</translation></message>"),
        catalog(message() + message()),
        catalog(message(status="unknown")),
        catalog(message().replace("<message>", '<message numerus="maybe">')),
        catalog(message().replace("%1</translation>", "%1<b/></translation>")),
        catalog(message().replace("%1</translation>", '<byte value="invalid"/></translation>')),
        catalog(message().replace("%1</translation>", '<byte value="x10000"/></translation>')),
        catalog(message().replace("%1</translation>", '<byte value="49">bad</byte></translation>')),
        catalog(message().replace("<message>", '<message numerus="yes">')),
        catalog(message().replace("</message>", "<translation/></message>")),
        '<!DOCTYPE TS [<!ENTITY bad SYSTEM "file:///etc/passwd">]><TS/>',
    ],
)
def test_invalid_xml_and_structure_fail(tmp_path: Path, content: str) -> None:
    with pytest.raises((ValueError, XMLParseError)):
        checker.parse_catalog(write_catalog(tmp_path, content))


@pytest.mark.parametrize(
    "replacement",
    [
        message(translation="Stop mode"),
        message("Changed source %1 %3"),
        message("Legacy %2", "updated but still broken"),
        message("Legacy %2", "historical defect", status="unfinished"),
        message("Legacy %2", "historical defect", comment="new meaning"),
        message("Legacy %2", "historical defect", identifier="new-id"),
        message("Legacy %2", forms=["historical defect"]),
    ],
)
def test_changed_identity_or_value_is_checked(repo: Path, replacement: str) -> None:
    write_catalog(repo, catalog(replacement))
    errors, _, checked = checker.validate(repo, "HEAD", [])
    assert checked == 1
    assert errors
    assert f"{CATALOG}: context='PIDTuning'" in errors[0]
    assert "source=" in errors[0]


def test_context_and_language_changes_are_checked(repo: Path) -> None:
    for attributes in ({"context": "Other"}, {"language": "zh_CN"}):
        write_catalog(repo, catalog(message("Legacy %2", "historical defect"), **attributes))
        assert checker.validate(repo, "HEAD", [CATALOG])[0]


def test_renamed_catalog_is_new(repo: Path) -> None:
    (repo / CATALOG).rename(repo / "translations/renamed.ts")
    errors, files, messages = checker.validate(repo, "HEAD", [])
    assert (files, messages) == (1, 2)
    assert errors


def test_empty_baseline_checks_all_messages(repo: Path) -> None:
    errors, files, messages = checker.validate(repo, "EMPTY", [])
    assert (files, messages) == (1, 2)
    assert errors


def test_shallow_history_cannot_silently_skip(repo: Path, tmp_path: Path) -> None:
    base = git(repo, "rev-parse", "HEAD")
    write_catalog(repo, catalog(message(translation="bad")))
    commit_fixture(repo)
    shallow = tmp_path / "shallow"
    git(tmp_path, "clone", "-q", "--depth=1", repo.as_uri(), str(shallow))
    with pytest.raises(subprocess.CalledProcessError):
        checker.validate(shallow, base, [])


@pytest.mark.parametrize("baseline", [False, True])
def test_xml_errors_identify_current_or_baseline_catalog(repo: Path, baseline: bool) -> None:
    write_catalog(repo, "<TS>")
    if baseline:
        commit_fixture(repo)
        write_catalog(repo, catalog(message()))
    with pytest.raises(ValueError, match=f"{'baseline HEAD:' if baseline else ''}{CATALOG}"):
        checker.validate(repo, "HEAD", [])


@pytest.mark.parametrize("name", ["translations/missing.ts", "../outside.ts", "tools/code.ts"])
def test_invalid_requested_paths_fail(repo: Path, name: str) -> None:
    with pytest.raises((ValueError, FileNotFoundError)):
        checker.validate(repo, "HEAD", [name])


def test_symlink_catalog_is_rejected(repo: Path) -> None:
    link = repo / "translations/link.ts"
    link.symlink_to(repo / CATALOG)
    with pytest.raises(ValueError, match="regular repository file"):
        checker.validate(repo, "HEAD", [])


def test_unreadable_catalog_is_not_skipped(
    repo: Path, monkeypatch: pytest.MonkeyPatch, capsys
) -> None:
    def fail(*args, **kwargs):
        raise PermissionError("unreadable catalog")

    monkeypatch.chdir(repo)
    monkeypatch.setattr(checker, "parse_catalog", fail)
    assert checker.main([CATALOG]) == 1
    assert "unreadable catalog" in capsys.readouterr().err


def test_cli_base_environment_and_override(repo: Path, monkeypatch, capsys) -> None:
    monkeypatch.chdir(repo)
    monkeypatch.setenv("PRE_COMMIT_FROM_REF", "missing-base")
    assert checker.main([]) == 1
    assert "missing-base" in capsys.readouterr().err
    assert checker.main(["--base-ref", "HEAD", CATALOG]) == 0
    assert (
        "Checked 0 new/changed message(s) in 1 catalog(s) against HEAD." in capsys.readouterr().out
    )


@pytest.mark.parametrize("clone", ["full", "shallow"])
def test_pr_merge_checkout_skips_newer_base_branch_messages(
    tmp_path: Path, isolated_git: None, monkeypatch, capsys, clone: str
) -> None:
    pr = pr_merge_checkout(
        tmp_path,
        base={CATALOG: catalog(message()), "translations/other.ts": catalog(message())},
        newer_base={"translations/other.ts": catalog(message(translation="bad"))},
        pr={CATALOG: catalog(message(), message("Second %1", "%1"))},
    )
    monkeypatch.chdir(getattr(pr, clone))
    assert checker.main(["--base-ref", pr.fork_point, "--head-sha", pr.pr_head]) == 0
    expected = f"Checked 1 new/changed message(s) in 1 catalog(s) against {pr.base_tip}."
    assert expected in capsys.readouterr().out
    if clone == "full":
        # The event's older base SHA would blame the PR for the base branch's newer message.
        assert checker.main(["--base-ref", pr.fork_point]) == 1


def test_module_entrypoint_and_default_head(repo: Path) -> None:
    env = {key: value for key, value in os.environ.items() if not key.startswith("PRE_COMMIT_")}
    env["PYTHONPATH"] = str(REPO_ROOT / "tools")
    write_catalog(repo, catalog(message(translation="bad")))
    result = subprocess.run(
        [sys.executable, "-m", "translations.check_placeholders"],
        cwd=repo,
        env=env,
        text=True,
        capture_output=True,
        check=False,
    )
    assert result.returncode == 1
    assert "missing: '%1'" in result.stderr


def test_pre_commit_workflow_checks_translation_only_changes() -> None:
    # pre-commit.yml runs on every path, and its --changed run hands this hook the PR base through
    # PRE_COMMIT_FROM_REF, so translation-only PRs need no workflow of their own.
    workflow = load_workflow("pre-commit.yml")
    for event in ("pull_request", "push"):
        filters = workflow["on"][event] or {}
        assert "paths" not in filters
        assert "paths-ignore" not in filters
    steps = workflow["jobs"]["pre-commit"]["steps"]
    run = next(step for step in steps if step.get("name") == "Run pre-commit")
    assert "--changed" in run["run"]
    assert "qt-translation-placeholders" not in run.get("env", {}).get("SKIP", "")
    assert "qt-translation-placeholders" not in pre_commit.CI_SKIPPED_HOOKS


def test_pre_commit_hook_uses_catalog_filter_and_existing_runner() -> None:
    config = load_yaml(".pre-commit-config.yaml")
    hook = next(
        hook
        for repo in config["repos"]
        for hook in repo["hooks"]
        if hook["id"] == "qt-translation-placeholders"
    )
    assert hook["entry"] == (
        "uv run --frozen --directory tools --group scripts python -m translations.check_placeholders"
    )
    assert hook["files"] == r"^translations/.*\.ts$"
    assert hook["language"] == "system"
    assert hook.get("pass_filenames", True)
