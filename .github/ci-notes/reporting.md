# CI Notes: Reporting and Publishing

What a build reports and publishes. To read a failed check, start at the
[CI overview](../ci-overview.md#a-check-failed).

## Job Summaries

Scripts build each section with `common.markdown.summary_section` (title, facts table, optional
body, collapsed long listings) and format values with `common.format`. A build job reads top-down:

| Section | Written by |
| --- | --- |
| Setup (also after a failed setup step) | `build-setup` (`setup_summary.py`) |
| Configure, Build (also after failures) | `cmake-configure`, `cmake-build` (`cmake_helper.py`) |
| Android Lint (Linux leg), APK check | `android_lint.py`, `android_apk_check.py` |
| Unit and Integration Tests | `run-unit-tests` (`junit_report.py`) |
| Coverage, Binary size | `coverage_report.py --step-summary`, `size_analysis.py` |
| Artifact report | `artifact-report` (`artifact_report.py`) |
| Boot test, Artifact | `verify_executable.py` or `ios_boot_test.py`, `attest_helper.py prepare` |
| Disk | `disk-watch`'s post step; warns when free space falls below 10% of the volume (kept between 5 and 10 GiB) |

Docker, pre-commit, Code Analysis, and the other tool jobs use the same layout. What actions upload
after a failure is listed in [`actions/README.md`](../actions/README.md#action-notes).

## Annotations and Logs

- An uncaught exception in a CI Python entrypoint becomes an error annotation
  (`tools/_bootstrap.py`) with a failed command's last output lines; URL credentials and
  `Authorization` values are hidden.
- Annotations are for problems: first configure and build errors, failed tests, and "Flaky test"
  warnings. Routine timings are plain log lines.
- Scripts call the GitHub API through `gh` via `common.gh_actions` (`gh()` calls default to a 120 s
  timeout).

## Test Results and Coverage

- `test-phase` runs Unit, then Integration even if Unit failed. `cmake_helper.py ctest` reruns
  failed tests once ([details](../../test/README.md#ci-retries-and-the-flaky-label)). Empty test
  selections fail (`--no-tests=error`).
- Set the repository variable `CODECOV_TEST_ANALYTICS=true` to upload Linux JUnit results to Codecov
  test analytics (OIDC, informational).
- **Coverage**: GCC's counters aren't atomic, for speed; gcovr tolerates the negative ones that threads
  or a known GCC bug leave, and reports discarded counters.
  - Codecov receives only the Cobertura `coverage.xml`, over OIDC (fork PRs upload tokenless). It
    posts no comment and no `codecov/project` or `codecov/patch` check (`.github/codecov.yml`): its
    percentage counts partly covered lines as missed, so it contradicted Build Results, which links to
    it, and the checks sometimes stayed "in progress" for good.
  - The job summary, threshold check, and Build Results comment read gcovr's
    `coverage-summary.json` and count `src/` only; the HTML report also shows `test/`. `coverage_report.py` fails if the tests wrote no `.gcda` files.
  - `verify_coverage_thresholds.py --build-dir` reads thresholds from `CMakeCache.txt` and compares
    exact covered/total counts.

## Build Results

`build-results.yml` posts one PR comment (also its job summary) and, for Code Analysis, an inline
review.

- It runs on `workflow_run` completion, so GitHub uses the default branch's copy. Only pull request
  builds start a job
  (`test_build_results_workflow.py::test_only_a_pull_request_build_starts_a_job`).
- Every trigger updates the same comment (`<!-- build-results -->`, forks included), after checking
  that the PR head is still the build's commit. The last workflow to finish renders the final state.
- The comparison base is the base branch's tip when the triggering run was created.
  `pull_request.base.sha` can be weeks old and is only the fallback.
- Comparisons use the base commit's own `push` builds, per platform, so a missing base build only
  blanks its rows. Single-ABI PR APKs are not compared with multi-ABI release APKs.
- WIP and optional pre-commit failures do not change the verdict.
- Coverage counts `src/` only, as on Codecov. Names from pull requests are escaped.
- Tests that got slower than in the base build are listed for information and never change the
  verdict. Runners differ, so one run is a hint, not a measurement.
- Build Profile runs on a free GitHub-hosted runner and takes about 45 minutes, usually as the last
  check: it compiles without a cache or its times would mean nothing. Its section never changes the
  verdict, but a failed build does.

**Triggers.** Dependency Review, Check Links, and Docs do not trigger the comment (`REFRESHED_BY`
in `test_platform_workflow_names.py`). They only add a status and finish before CodeQL, which runs
on every PR, so a later trigger picks them up; leaving them out saved 16% of Build Results runs. A
status stays stale only if one of them ends after every trigger (for example a late re-run);
re-running any trigger refreshes it. To add a workflow to `REFRESHED_BY`, show that it is never a
commit's last check.
`test_platform_workflow_names.py::test_build_results_triggers_on_every_pull_request_workflow`
enforces the lists.

**Inline review** (`analysis-review` job, `analysis_review.py`):

- Posts bug-class findings (errors, `bugprone-*`, `clang-analyzer-*`) on lines the PR adds, as one
  `COMMENT` review. A finding is never repeated, even after its line moves.
- At most 10 comments per PR over all reviews
  (`tools/tests/ci/reporting/test_analysis_review.py::test_a_pull_request_gets_ten_finding_comments_over_all_its_reviews`);
  errors are posted past that, at most 25 per review and 2 compile errors per file.
- Other warnings (`performance-*`, Clazy, cppcheck, qmllint, and `bugprone-unchecked-optional-access`, which often
  misses that a value was checked) appear only in the comment.
- Files the merge with the base branch changed are skipped, since line numbers can differ.
- It runs in its own concurrency group so a queued comment job cannot cancel it, and only warns on
  failure.

## Attestation and Upload

`attest-and-upload` writes the `.sha256` sidecar, CPM SBOM, and `.build.json` build identity, then
uploads the artifact. Outside pull requests it also scans an SPDX SBOM and attests provenance and
SBOM with `actions/attest`.

The action publishes nothing and takes no credentials. Its `publish` input marks the package, and
Publish Builds publishes a commit's marked packages once every platform has built it: for a branch
even when a job that builds no package failed, for a release tag only when everything passed
([platforms.md](platforms.md#publish-builds)).

## Artifact Report

Each build job that creates a distributable package runs `artifact-report` right after packaging.

- The baseline is the same-named artifact from the newest successful non-PR `master` run of the
  workflow (needs `actions: read`). A size change beyond `size-threshold` (10% by default) warns,
  never fails. Without a baseline it reports this build's sizes only.
- **GPL check**: the step fails if the package contains a denylisted library or plugin
  (`gstreamer_plugin_policy.gpl_denylist` in `.github/build-config.json`), or, in APK, App Bundle,
  and IPA (static GStreamer), a binary with x264 or x265 linked in. A package it cannot list also
  fails.
- An AppImage built with Ubuntu's GStreamer fails it: `libgstlibav.so` loads Ubuntu's `libavcodec`,
  which links `libx264` and `libx265`, outside the directories the CMake install check covers.
  `linux.yml` therefore builds GStreamer, whose FFmpeg has no GPL parts.

## GitHub Pages Site

`pages.yml` builds <https://mavlink.github.io/qgroundcontrol/> with
`tools/ci/publish/pages_site.py build --out _site`. Each deploy replaces the whole site.

| Part | Content |
| --- | --- |
| `index.html` | CI health dashboard of `master` push runs: durations, artifact sizes, tests, coverage, analysis warnings, recently failed tests |
| `data/history.json` | One record per (commit, workflow), kept up to 1,000 commits or 365 days |
| `schemas/` | `factmetadata.schema.json`, whose `$id` must be its URL there |
| `downloads/` | `PUBLISHED_BUILDS` under S3 `builds/master/` with checksums and `gh attestation verify` instructions |
| `api/` | Latest `master` Doxygen artifact, else a link to <https://api.qgroundcontrol.com> (still deployed by Doxygen; moving it is a later admin step) |

- **History has no data branch**: each build reads it back from the live site and adds recent runs.
  A fetch error fails the build, as does a 404 after any successful deploy, rather than publish a
  truncated history. To start over after losing it, dispatch `pages.yml` with `new_history`.
- **Security**: it never runs on pull requests, whose artifacts must not reach the site. The build
  job runs only in `mavlink/qgroundcontrol` with read permissions; only the deploy job has
  `pages: write` and `id-token: write`, in the `github-pages` environment.
- **Setup**: enable Pages with source "GitHub Actions" (Settings → Pages) before the first deploy.
