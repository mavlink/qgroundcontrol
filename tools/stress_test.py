#!/usr/bin/env python3
"""Run many copies of CTest tests at once to surface races and timing assumptions.

Each copy gets its own home, settings, cache, and temporary directory, which the copies of a plain
`ctest --repeat` would share. More copies than CPUs starve each other, as a busy CI runner does.
Linux only: other systems do not take these directories from the environment.

Examples:
    ./tools/stress_test.py PlanGeoMapUITest                  # Every shard, 4 rounds of 2 copies per CPU
    ./tools/stress_test.py 'PlanGeoMapUITest.1' --copies 60  # One shard, 60 copies at once
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Any

import _bootstrap as _bootstrap
from common.junit import failure_excerpt
from common.logging import log_error, log_info, log_ok
from common.paths import REPO_ROOT
from common.proc import MissingToolError, output_text, require_tools, run_captured

if TYPE_CHECKING:
    from collections.abc import Mapping

DEFAULT_TIMEOUT = 180.0


@dataclass(frozen=True)
class CTest:
    name: str
    command: tuple[str, ...]
    environment: dict[str, str] = field(default_factory=dict)
    unset: frozenset[str] = frozenset()
    directory: str | None = None
    timeout: float = DEFAULT_TIMEOUT


@dataclass(frozen=True)
class Failure:
    test: str
    reason: str
    log: Path


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("test", help="CTest name, without the shard suffix to run every shard")
    parser.add_argument("-B", "--build-dir", type=Path, default=REPO_ROOT / "build")
    parser.add_argument("-C", "--build-config", default="Debug", help="Default: %(default)s")
    parser.add_argument(
        "-c",
        "--copies",
        type=int,
        default=2 * (os.cpu_count() or 1),
        help="Copies running at once (default: 2 per CPU)",
    )
    parser.add_argument("-r", "--rounds", type=int, default=4, help="Default: %(default)s")
    args = parser.parse_args(argv)
    if args.copies < 1 or args.rounds < 1:
        parser.error("--copies and --rounds must be positive")
    return args


def parse_tests(listing: Mapping[str, Any], name: str) -> list[CTest]:
    """Select a suite, its shards, or a single member of a batch from `ctest --show-only=json-v1`."""
    wanted = re.compile(rf"{re.escape(name)}(\.\d+)?")
    tests = []
    for entry in listing.get("tests", []):
        if not entry.get("command"):
            continue
        test_name = entry["name"]
        command = tuple(entry["command"])
        properties = {item["name"]: item["value"] for item in entry.get("properties", [])}
        timeout = float(properties.get("TIMEOUT", DEFAULT_TIMEOUT))
        if not wanted.fullmatch(test_name):
            suites = [
                arg.removeprefix("--unittest:") for arg in command if arg.startswith("--unittest:")
            ]
            if name not in suites or ".".join(suites) != test_name:
                continue
            test_name = name
            if "TIMEOUT" in properties:
                timeout /= len(suites)
            command = tuple(
                arg
                for arg in command
                if not arg.startswith("--unittest:") or arg == f"--unittest:{name}"
            )
        environment = dict(item.split("=", 1) for item in properties.get("ENVIRONMENT", []))
        unset = set()
        for modification in properties.get("ENVIRONMENT_MODIFICATION", []):
            variable, operation = modification.split("=", 1)
            action, _, value = operation.partition(":")
            if action == "set":
                environment[variable] = value
            elif action == "unset":
                environment.pop(variable, None)
                unset.add(variable)
            else:
                raise ValueError(f"{entry['name']}: unsupported environment change {modification}")
        tests.append(
            CTest(
                name=test_name,
                command=command,
                environment=environment,
                unset=frozenset(unset),
                directory=properties.get("WORKING_DIRECTORY"),
                timeout=timeout,
            )
        )
    return tests


def list_tests(build_dir: Path, config: str, name: str) -> list[CTest]:
    ctest = require_tools("ctest")["ctest"]
    result = run_captured(
        [ctest, "--test-dir", str(build_dir), "-C", config, "--show-only=json-v1"], check=True
    )
    return parse_tests(json.loads(result.stdout), name)


def isolated_environment(test: CTest, home: Path) -> dict[str, str]:
    """Return the test's environment with every per-user directory below *home*."""
    environment = {key: value for key, value in os.environ.items() if key not in test.unset}
    environment |= test.environment
    for variable, directory in {
        "HOME": ".",
        "XDG_CACHE_HOME": "cache",
        "XDG_CONFIG_HOME": "config",
        "XDG_DATA_HOME": "data",
        "TMPDIR": "tmp",
    }.items():
        path = home / directory
        path.mkdir(parents=True, exist_ok=True)
        environment[variable] = str(path)
    return environment


def run_copy(test: CTest, run_dir: Path) -> Failure | None:
    """Run one copy in *run_dir*, which is kept only if the copy fails."""
    environment = isolated_environment(test, run_dir / "home")
    try:
        result = run_captured(
            test.command, cwd=test.directory, env=environment, timeout=test.timeout
        )
        if result.returncode == 0:
            shutil.rmtree(run_dir, ignore_errors=True)
            return None
        output, reason = result.stdout + result.stderr, f"exit code {result.returncode}"
    except subprocess.TimeoutExpired as error:
        output = "".join(output_text(part) for part in (error.stdout, error.stderr))
        reason = f"timed out after {test.timeout:g} s"
    log = run_dir / "output.log"
    log.write_text(output, encoding="utf-8")
    shutil.rmtree(run_dir / "home", ignore_errors=True)
    excerpt = failure_excerpt("", output)
    return Failure(test.name, excerpt[0] if excerpt else reason, log)


def stress(tests: list[CTest], *, copies: int, rounds: int, output_dir: Path) -> list[Failure]:
    """Run *copies* x *rounds* copies, spread evenly over *tests*, and return the failures."""
    total = copies * rounds
    with ThreadPoolExecutor(max_workers=copies) as pool:
        results = pool.map(
            lambda index: run_copy(
                tests[index % len(tests)], output_dir / f"{tests[index % len(tests)].name}-{index}"
            ),
            range(total),
        )
        return [failure for failure in results if failure is not None]


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    if sys.platform != "linux":
        log_error("stress_test.py runs on Linux only")
        return 2
    try:
        tests = list_tests(args.build_dir, args.build_config, args.test)
    except (MissingToolError, subprocess.CalledProcessError) as error:
        log_error(f"Cannot list the tests of {args.build_dir}: {error}")
        return 2
    if not tests:
        log_error(f"No test called {args.test} in {args.build_dir}")
        return 2

    total = args.copies * args.rounds
    log_info(f"{total} runs of {', '.join(test.name for test in tests)}, {args.copies} at once")
    output_dir = Path(tempfile.mkdtemp(prefix="qgc-stress-"))
    failures = stress(tests, copies=args.copies, rounds=args.rounds, output_dir=output_dir)
    if not failures:
        shutil.rmtree(output_dir, ignore_errors=True)
        log_ok(f"All {total} runs passed")
        return 0
    log_error(f"{len(failures)} of {total} runs failed; logs are in {output_dir}")
    for (test, reason), count in Counter((f.test, f.reason) for f in failures).most_common():
        print(f"{count:4} x {test}: {reason}")
    return 1


if __name__ == "__main__":
    sys.exit(main())
