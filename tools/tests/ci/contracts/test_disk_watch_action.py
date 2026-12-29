"""disk-watch samples the workspace volume in the background and reports the job's peak at its end."""

from __future__ import annotations

import json
import os
import re
import shutil
import signal
import subprocess
from pathlib import Path
from typing import TYPE_CHECKING

import pytest
from common.proc import wait_until

from ..._helpers import REPO_ROOT, load_action, process_alive
from .._workflows import local_action, step_groups

if TYPE_CHECKING:
    from collections.abc import Callable, Iterator

ACTION = REPO_ROOT / ".github/actions/disk-watch"
GIB = 1024**3
PIB = 1024**5


def _node() -> str:
    node = shutil.which("node")
    if not node:
        pytest.skip("node is not installed")
    version = subprocess.run([node, "--version"], capture_output=True, text=True, check=True)
    major, minor = (int(part) for part in version.stdout.strip().lstrip("v").split(".")[:2])
    if (major, minor) < (18, 15):
        pytest.skip("fs.statfsSync needs Node 18.15 or later")
    return node


@pytest.fixture
def runner(tmp_path: Path) -> dict[str, str]:
    (tmp_path / "temp").mkdir()
    (tmp_path / "workspace").mkdir()
    (tmp_path / "state").touch()
    env = {
        key: value
        for key, value in os.environ.items()
        if not key.startswith(("GITHUB_", "STATE_", "INPUT_"))
    }
    return {
        **env,
        "RUNNER_TEMP": str(tmp_path / "temp"),
        "GITHUB_WORKSPACE": str(tmp_path / "workspace"),
        "GITHUB_STATE": str(tmp_path / "state"),
        "GITHUB_STEP_SUMMARY": str(tmp_path / "summary.md"),
        "INPUT_INTERVAL-SECONDS": "0.05",
    }


@pytest.fixture
def samplers() -> Iterator[list[int]]:
    """Sampler PIDs to stop if a test fails before its post step does."""
    pids: list[int] = []
    yield pids
    for pid in pids:
        if process_alive(pid):
            os.kill(pid, signal.SIGTERM)


def _run(node: str, script: str, env: dict[str, str]) -> str:
    result = subprocess.run(
        [node, str(ACTION / script)],
        env=env,
        capture_output=True,
        text=True,
        timeout=30,
        check=True,
    )
    return result.stdout


def _saved_state(env: dict[str, str]) -> dict[str, str]:
    lines = Path(env["GITHUB_STATE"]).read_text(encoding="utf-8").splitlines()
    return dict(line.split("=", 1) for line in lines if "=" in line)


@pytest.fixture
def use_volume(runner: dict[str, str], tmp_path: Path) -> Callable[[int], None]:
    """Replaces the volume, which parallel tests also fill and empty, with a 100 GiB one; sets the GiB used."""
    used = tmp_path / "used"
    preload = tmp_path / "volume.cjs"
    preload.write_text(
        f"""const fs = require("node:fs");
fs.statfsSync = () => {{
  const free = 100 - Number(fs.readFileSync({json.dumps(str(used))}, "utf8"));
  return {{ bsize: {GIB}, blocks: 100, bfree: free, bavail: free }};
}};
require("node:module").syncBuiltinESMExports();
""",
        encoding="utf-8",
    )
    runner["NODE_OPTIONS"] = f"--require={json.dumps(str(preload))}"

    def use(gib: int) -> None:
        # Renamed into place, so that the sampler never reads a partial file
        pending = tmp_path / "used.tmp"
        pending.write_text(str(gib), encoding="utf-8")
        pending.replace(used)

    return use


def test_post_reports_a_peak_reached_between_steps_and_stops_the_sampler(
    runner: dict[str, str], samplers: list[int], use_volume: Callable[[int], None]
) -> None:
    node = _node()
    use_volume(20)
    started = _run(node, "main.mjs", runner)
    assert started.startswith(f"Watching disk use of {runner['GITHUB_WORKSPACE']} every 0.05s:")
    saved = _saved_state(runner)
    pid = int(saved["pid"])
    samplers.append(pid)
    state_path = saved["state"]
    assert process_alive(pid)

    def samples() -> int:
        try:
            return json.loads(Path(state_path).read_text(encoding="utf-8"))["samples"]
        except (OSError, ValueError, KeyError):
            return 0

    # A later step fills the volume for a while, then cleans up before the job ends.
    use_volume(60)
    first = samples()
    wait_until(lambda: samples() >= first + 2, timeout=10, interval=0.05)
    use_volume(30)

    reported = _run(node, "post.mjs", {**runner, "STATE_pid": str(pid), "STATE_state": state_path})
    wait_until(lambda: not process_alive(pid), timeout=10, interval=0.05)

    workspace = re.escape(runner["GITHUB_WORKSPACE"])
    assert re.fullmatch(
        rf"Disk use of {workspace} \(100\.0 GiB volume, \d+ samples\): start 20\.0 GiB, "
        r"peak 60\.0 GiB \(60%\) at \S+ with 40\.0 GiB free, end 30\.0 GiB\n",
        reported,
    )
    # Laid out like every other job-summary section (common.markdown.summary_section).
    summary = Path(runner["GITHUB_STEP_SUMMARY"]).read_text(encoding="utf-8")
    assert re.fullmatch(
        r"### Disk\n\n\| Item \| Value \|\n\| --- \| --- \|\n"
        rf"\| Volume \| 100\.0 GiB \({workspace}\) \|\n\| Start \| 20\.0 GiB used \|\n"
        r"\| Peak \| 60\.0 GiB used \(60%\), 40\.0 GiB free, at \S+ \|\n"
        r"\| End \| 30\.0 GiB used \|\n\n",
        summary,
    )


def test_disk_watch_never_fails_the_job(runner: dict[str, str]) -> None:
    node = _node()
    missing = {**runner, "GITHUB_WORKSPACE": os.path.join(runner["RUNNER_TEMP"], "missing")}
    assert _run(node, "main.mjs", missing).startswith("::warning::Disk watch could not start:")
    # A post step without a started sampler reports nothing and still succeeds.
    assert _run(node, "post.mjs", runner) == "Disk watch recorded no samples\n"


def test_low_free_threshold_is_a_tenth_of_the_volume_between_5_and_10_gib() -> None:
    node = _node()
    # Hosted macOS reports its whole 320 GiB disk, where 25 GiB free is normal.
    totals = [20 * GIB, 50 * GIB, 80 * GIB, 130 * GIB, 320 * GIB]
    script = (
        f'import {{ lowFreeThreshold }} from "{(ACTION / "disk.mjs").as_uri()}";\n'
        f"console.log(JSON.stringify({totals}.map(lowFreeThreshold)));"
    )
    result = subprocess.run(
        [node, "--input-type=module", "-e", script],
        capture_output=True,
        text=True,
        timeout=30,
        check=True,
    )
    assert json.loads(result.stdout) == [5 * GIB, 5 * GIB, 8 * GIB, 10 * GIB, 10 * GIB]


@pytest.mark.parametrize(
    ("free", "warns"),
    [
        pytest.param(4 * GIB, True, id="below-5-GiB"),
        pytest.param(9 * GIB, True, id="below-the-10-GiB-cap"),
        # 10% of a large volume would warn with plenty left (hosted macOS reports 320 GiB).
        pytest.param(PIB // 20, False, id="large-volume-above-the-cap"),
        pytest.param(PIB // 2, False, id="half-free"),
    ],
)
def test_post_warns_when_the_least_free_space_falls_below_the_threshold(
    runner: dict[str, str], free: int, warns: bool
) -> None:
    node = _node()
    # A recorded peak on a 1 PiB volume, which the post step's own sample cannot exceed.
    peak = {"total": PIB, "used": PIB - free, "free": free, "at": "2026-10-23T12:00:00.000Z"}
    state_path = Path(runner["RUNNER_TEMP"], "disk-watch.json")
    workspace = runner["GITHUB_WORKSPACE"]
    state_path.write_text(
        json.dumps({"path": workspace, "start": peak, "peak": peak, "last": peak, "samples": 1}),
        encoding="utf-8",
    )
    reported = _run(node, "post.mjs", {**runner, "STATE_state": str(state_path)})

    warnings = [line for line in reported.splitlines() if line.startswith("::warning")]
    summary = Path(runner["GITHUB_STEP_SUMMARY"]).read_text(encoding="utf-8")
    (peak_row,) = (line for line in summary.splitlines() if line.startswith("| Peak |"))
    if warns:
        threshold = 10.0
        assert warnings == [
            f"::warning title=Disk nearly full::Only {free / GIB:.1f} GiB of 1048576.0 GiB was "
            f"free on {workspace} at {peak['at']} ({round(100 * (PIB - free) / PIB)}%25 used; "
            f"warning below {threshold:.1f} GiB: 10%25 of the volume, between 5 and 10 GiB)"
        ]
        assert peak_row.startswith("| Peak | ⚠️ ")
    else:
        assert warnings == []
        assert "⚠️" not in summary


def test_scripts_read_every_input_under_the_runner_s_variable_name() -> None:
    # The runner passes a JavaScript action's inputs as INPUT_<NAME>, upper-cased, hyphens kept.
    scripts = "".join(script.read_text() for script in ACTION.glob("*.mjs"))
    inputs = load_action("disk-watch")["inputs"]
    assert inputs
    for name in inputs:
        assert f'process.env["INPUT_{name.upper()}"]' in scripts


def test_action_runs_from_its_own_scripts_with_node_builtins_only() -> None:
    runs = load_action("disk-watch")["runs"]
    for entry in ("main", "post"):
        assert (ACTION / runs[entry]).is_file()
    # No package.json or dist/: every import must be a Node built-in or a sibling module.
    for script in ACTION.glob("*.mjs"):
        for module in re.findall(r'^import .* from "([^"]+)";$', script.read_text(), re.MULTILINE):
            assert module.startswith(("node:", "./")), f"{script.name}: {module}"
            if module.startswith("./"):
                assert (ACTION / module).is_file(), f"{script.name}: {module}"


def test_disk_watch_starts_first_wherever_it_is_used() -> None:
    # Started first, its post step runs last: after packaging and every cache save.
    watched = [
        (label, [local_action(step) for step in steps].index("disk-watch"))
        for label, _, steps in step_groups()
        if any(local_action(step) == "disk-watch" for step in steps)
    ]
    assert watched
    assert all(index == 0 for _, index in watched), watched
