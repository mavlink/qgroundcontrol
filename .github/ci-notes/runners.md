# CI Notes: Runners

Where jobs run: RunsOn pools, managed images, the runner's Python, debugging, and Copilot
environments.

## RunsOn Runners

- Upstream jobs (`github.repository_owner == 'mavlink'`, fork PRs included) use the RunsOn pools in
  `.github/runs-on.yml`; independent forks fall back to GitHub-hosted runners and cache. macOS, iOS,
  Windows arm64, and Android's macOS leg are always GitHub-hosted.
- **Unique labels**: GitHub gives a runner to any queued job with an identical label, so shared
  labels let matrix siblings steal runners. Each job builds
  `runs-on=<run_id>-<job id>-<run_attempt>-<matrix entry>/runner=<pool>` in its `runs-on` (job id
  written literally; matrix entry is `strategy.job-index`). Windows uses `pool=<warm pool>` when
  `RUNS_ON_WINDOWS_POOL` is set. The runner-image smoke test is the one exception.
- Pools list exact instance types in on-demand priority order. All events use on-demand capacity,
  because a reclaimed Spot instance discards a whole build.
- RunsOn reads `runs-on.yml` **only from the default branch**. An unknown `runner=` fails to launch,
  and labels must repeat any setting needed before a config change merges (such as the Windows
  builder's volume size). The `runs-on-lint` hook and `test_runs_on_config.py` check the config.
- `runs-on/action` enables Magic Cache and the cost summary (and sccache for the
  [pilot](caching.md#sccache-pilot)) and skips itself off RunsOn, so jobs call it unconditionally.
  Paid CloudWatch metrics stay off; "Complete runner" already charts resources.
- Harden-Runner's community tier audits GitHub-hosted runners only, so RunsOn jobs skip it.
- **apt mirror**: on RunsOn, `apt_install_retry.py --update` switches the Ubuntu archive to the
  region's EC2 mirror, because the public archive was sometimes very slow. Security entries stay on
  their original host, apt still verifies signatures, and a failing mirror falls back to the
  original sources.

## Managed Runner Images

- `runner-images.yml` (manual, plus weekly once `RUNS_ON_AMI_SUBNET_ID` is set) builds a QGC Ubuntu
  24 x64 AMI, smoke-tests it, and promotes it only from the default branch. `qt-install` reuses its
  preinstalled SDK only when version, architecture, and modules match. The `packer-validate` hook
  checks the template without AWS credentials.
- The image (`RUNS_ON_LINUX_BUILDER`) and the organization-level Windows warm pool
  (`RUNS_ON_WINDOWS_POOL`) are opt-in repository variables. Setup:
  [runner-images/README.md](../runner-images/README.md).
- The Windows builder uses `windows25-full-x64`, which ships MSVC (`windows22-full-x64` does not).
  Its volume is 130 GB because the image alone takes about 75 GB and 100 GB ran out.

## The Runner's Python

- Steps before `setup-python`, or in jobs without it, use the image's `python3`, so their scripts
  import only the standard library and stdlib-only `tools/` modules
  ([rule and test](../../tools/ci/README.md#shared-code-and-bootstrapping)). It must be at least the
  version in `tools/.python-version`: `ubuntu-22.04` (3.10) is too old for such jobs.
- `setup-python` syncs frozen groups from `tools/uv.lock` into `tools/.venv` (narrower calls keep
  installed groups) and adds it to `PATH`. The interpreter comes from `tools/.python-version`, so a
  sparse checkout with `tools/uv.lock` must include it. CMake and MAVLink generation use this
  environment and install nothing during a build.
- CI, Docker, VM, sysroot, and packaging glue is Python; shell is only for installing Python and
  loading container login profiles.

## Build Timelines and Runner Debugging

- Build and test jobs register `Kesin11/actions-timeline` (queueing and step timing in the job
  summary), except Linux `appimage-distros`. A timeline is a snapshot at that job's completion.
- **Debug a failed runner**: dispatch a platform or Docker workflow with `debug_runner`. Each failed
  job with a timeline opens an actor-only `mxschmitt/action-tmate` session.
  Connect with the SSH command in the step log and a key registered to your account; run
  `touch continue` in the checkout to finish. Setup plus session time out after 15 minutes.
  - Such a run has its own concurrency group.
  - No session opens for successes, PRs, tags, or cancelled jobs. A checkout failure, post-job
    cleanup failure, or job timeout cannot be inspected.
- **Manual runs upload to no store** (Play Store and TestFlight run only for `push`). Artifacts are
  signed as a push build of the ref would be: `android.yml` signs its primary APK with the release
  keystore on any ref when `ANDROID_KEYSTORE_PASSWORD` is set (denied only to PRs); `ios.yml` signs
  for the App Store only on a release tag with all App Store secrets and variables set. A dispatch
  on a tag that is not a `vX.Y.Z` tag on `Stable*` builds nothing
  ([release tags](platforms.md#release-tags)).
- Set `RUNNER_DEBUG=1` (re-run with debug logging) or `QGC_CI_DEBUG=1` for the Python fault handler,
  unbuffered output, and unraisable-exception annotations in CI scripts.

## Automatic Reruns

`rerun-transient.yml` reruns the failed jobs of a `master` push build once, when each of them lost its
runner or failed with an error listed in `TRANSIENT_ERRORS` in `rerun_transient.py`. Its job summary
names the cause of each. Retry a download in its own step where possible; this is for the failures no
step can retry, such as an action that fails to download.

- One other failure stops the rerun, since the run would stay red.
- A run with a newer push run is left alone: a rerun joins the branch's concurrency group and would
  cancel a push that waits there.
- Release tags are never rerun ([why](platforms.md#operating-it)).

## Copilot Agent Environments

- `copilot-setup-steps.yml` prepares the Copilot cloud agent (Qt, dependencies, caches,
  `just configure`). Copilot uses only the default branch's copy; run it by hand to check it.
- Sessions restore only the default branch's GitHub caches and cannot save. Daily and `master` runs
  therefore save the apt and Qt caches, and also upload apt downloads as the `copilot-apt-debs`
  artifact, since GitHub evicts those cache entries within hours.
- Slow steps time out within Copilot's roughly 20-minute setup budget, so a stall fails that step
  and Copilot starts anyway instead of cancelling the session.
- `copilot-code-review.yml` only checks out: review needs no build, its credential expires after
  about 30 minutes, and dependency installation could fail.
