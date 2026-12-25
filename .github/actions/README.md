# GitHub Actions

Local actions shared by workflows: composite, except `disk-watch` (JavaScript, for its post step).
See the [CI overview](../ci-overview.md) for what runs when, the [CI notes](../ci-notes/) for design,
and [`tools/ci/README.md`](../../tools/ci/README.md#script-index) for the scripts. Platform jobs
typically chain `build-setup`, `install-dependencies`, `cmake-configure`, `cmake-build`, tests,
packaging, `artifact-report`, `verify-executable`, and `attest-and-upload`.

Use them as `uses: ./.github/actions/<name>` after checking out the action directories and the
`tools/` helpers they run ([sparse checkout rule](../../tools/ci/README.md#shared-code-and-bootstrapping)).
The `$/` self-repository syntax is not used: on fork PRs the runner cannot load actions from the
merge commit (zizmor's `self-repository` audit is disabled).

## Action Index

| Action | Purpose |
| --- | --- |
| `android-emulator-test` | Boot an x86_64 AVD, run the APK's `--simple-boot-test`, collect diagnostics on failure |
| `artifact-report` | Compare package contents and size with `master`'s and check for GPL GStreamer code ([details](../ci-notes/reporting.md#artifact-report)); needs `actions: read` |
| `attest-and-upload` | Checksum, SBOM, attestations, and artifact upload |
| `aws-credentials` | AWS credentials via OIDC (preferred) or static keys; only for publishing, mirroring, and runner images, never builds |
| `build-action` | Build a JavaScript action from source when no release ships `dist/` (kept intentionally; no current callers) |
| `build-gstreamer` | Build the pinned GStreamer from source on Linux, or restore it from the cache; outputs its `root-dir` |
| `build-setup` | Runner preparation, Python, CMake, Ninja, caches, toolchains, SDKs, and Qt for a platform build |
| `cache` | Plan and restore compiler, moc, CPM, and GStreamer SDK caches; install ccache and mold |
| `cmake-build` | Build, save caches, upload Ninja reports, annotate errors |
| `cmake-configure` | Configure from a required preset; needs `qt-cmake` unless `use-qt-cmake: false` |
| `debug-runner` | Actor-only SSH session for failed manual runs (caller gates it and sets a step timeout) |
| `deploy-docs` | Deploy built docs to an external GitHub Pages repository |
| `disk-watch` | Report the job's disk use and warn when nearly full (`build-setup` and `docker` run it first) |
| `docker` | Build (and optionally push) a builder image and run the containerized build unprivileged |
| `free-disk-space` | `endersonmenezes/free-disk-space` with QGC's defaults |
| `install-dependencies` | Platform build dependencies, excluding CMake, Ninja, ccache, mold, and the GStreamer SDK on macOS and Windows; Linux `category` installs one category |
| `qt-install` | Reuse or install the pinned Qt (QGC's installer or aqtinstall via `QGC_QT_INSTALLER`), with caching |
| `run-unit-tests` | Run CTest, summarize and upload results, Codecov test analytics |
| `save-build-cache` | Save compiler and moc caches once per job |
| `scan-image` | Upload the Grype findings for a container image (and write its SBOM) or for an existing SBOM to code scanning; a pull request only checks that the scan works |
| `setup-python` | Set up uv and sync `tools/uv.lock` groups into `tools/.venv` |
| `test-phase` | Unit then Integration suites through `run-unit-tests` |
| `verify-executable` | Boot-test a binary, AppImage (its libraries audited first), DMG (bundle audited first), or Windows executable |

## External Action Reference Policy

Every action and reusable workflow outside `actions/*` and `github/*` is pinned to a full commit
SHA followed by its version, such as
`step-security/harden-runner@1d88384fd173af6ecb012dfd0264a306b711241a # v2.22.4`, because an
action's owner can move a tag but not change a commit. GitHub's own use a version tag, such as
`actions/checkout@v7`. See [updating and adding actions](../ci-notes/dependencies.md#github-actions).

Enforced by:

- [The zizmor policy](../zizmor.yml): `hash-pin`, or `ref-pin` for GitHub's own.
- `test_third_party_actions_are_pinned_to_commits_and_githubs_own_to_version_tags` in
  `tools/tests/ci/contracts/test_workflow_security_policy.py`: also requires the version comment and
  rejects branch references such as `actions/checkout@main`, which zizmor accepts.
- CodeQL's `actions/unpinned-tag` query.

Automated findings whose only concern is that an `actions/*` or `github/*` action is referenced by
a released version tag instead of a full commit SHA are accepted under this policy and need no code
change. Reference this section when dismissing them. The exception does not cover third-party,
unversioned, branch-referenced, or unknown actions, or warnings that report another security
problem.

## Action Notes

- **`test-phase`**: gate it on a successful build. CTest gets two slots per CPU, as in `just test`. It warns about
  tests slower than 60 s.
- **`run-unit-tests`**: select by labels and `tests-regex`. A test that passes on its single rerun
  no longer fails the step ([retry rules](../../test/README.md#ci-retries-and-the-flaky-label)).
  `upload-codecov` needs `id-token: write`.
- **`cmake-configure`, `cmake-build`, `test-phase`, `run-unit-tests`**: `build-dir` defaults to
  `${{ runner.temp }}/build`. Don't pass a build type; it comes from the preset.
  `cmake_helper.py` sets `QGC_STABLE_BUILD` for release tags and `Stable*` branches.
- **`cmake-configure`** uploads `cmake-configure.log`, `CMakeCache.txt`, and the configure log for
  seven days after a failure. **`cmake-build`** uploads Ninja reports even after a failed build and
  tees output to `output-file` (default `$RUNNER_TEMP/build-output.log`).
- **`cache` / `save-build-cache`**: keys, save rules, and retention are in
  [caching.md](../ci-notes/caching.md#compiler-and-moc-caches). Release tags use
  [no compiler or moc cache](../ci-notes/caching.md#release-tags).
- **`attest-and-upload`**:
  - The artifact is `$RUNNER_TEMP/build/<artifact-name>` unless `artifact-source-path` is set.
    `subject-name` defaults to `package-name`. Pull requests skip the SBOM scan and attestations.
  - `publish: 'true'` marks the package for [Publish Builds](../ci-notes/platforms.md#publish-builds)
    and fails unless `PUBLISHED_BUILDS` lists the name for the workflow.
  - A caller that can publish passes `job-id: ${{ job.check_run_id }}`. Without it the build passes
    with a warning, but the publisher refuses the package.
  - `companion-path` adds a file to the GitHub Release: an AppImage's `<artifact-name>.zsync` or a
    Windows installer's `<package-name>-symbols.zip`. It must be beside the package.
- **`verify-executable`**: a failed boot uploads a diagnostics directory (output, stacks or crash
  dumps, Windows PDB) for seven days, linked from the job summary. **`android-emulator-test`** links
  its `emulator-diagnostics-*` artifact the same way.
