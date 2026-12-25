# CI Notes: Platforms and Workflows

Non-obvious constraints and manual procedures for individual workflows: what builds, per-platform
settings, publishing, and signing. The [CI overview](../ci-overview.md) has the contributor summary.

## Change Detection

- Platform workflows (Linux, macOS, Windows, iOS, Android, Docker) call `_detect-changes.yml`.
  Pull requests build a platform only when its inputs changed (patterns in `detect_changes.py`);
  if the diff cannot be computed, they build anyway. Pushes, merge queues, and dispatches build
  everything (a push that changes only `docs/**` starts no platform workflow). Tags follow
  [Release tags](#release-tags).
- `_NOT_BUILD_INPUTS` drops Markdown and developer, lint, analysis, and reporting scripts first.
  A new script under `tools/` is therefore a build input until you add it there.
- A PR that changes only `tools/pyproject.toml` or `tools/uv.lock` builds Linux alone, as the
  canary; the Dev Container workflow's PR filter leaves those files out too.
- Docker images do not depend on application sources, so Docker PR builds react only to the CMake
  files among them. PRs build only the Ubuntu 24.04 and Android variants, whichever is affected;
  toolchain, dependency, and packaging changes (listed in `plan_docker_builds.py`) build all.
- **Gate jobs**: Linux, Windows, MacOS, Android, and iOS end with a gate job named after the
  workflow. A ruleset should require these five checks, not build jobs: skipped matrix jobs report
  unexpanded names, and the legs of Android and Windows differ by event. `test_required_check_gates.py` enforces the
  names and that each gate needs every other job. Which checks are required is a repository ruleset
  setting; upstream's required none on 2026-11-12.

## Compiler Settings

- **Unity builds**: Linux coverage, sanitizer and custom builds, the iOS simulator build (preset
  `lean-debug`), and the macOS and Windows Debug test legs (`*-ci-debug`). A redefinition or ambiguity error means two `.cc` files
  in one batch share file-local names or a file-scope `using namespace`: rename them or set
  `SKIP_UNITY_BUILD_INCLUSION`, and reproduce with `-DQGC_UNITY_BUILD=ON`. Apple batches differ
  from Linux, and adding or removing a source shifts later batches, so errors can appear in files
  a PR did not touch.
- `-g1` is enough for gcov and sanitizer stacks and keeps iOS simulator objects within the cache
  budget.
- CMake runs `rcc` through a launcher that pins embedded timestamps (so `qrc_*.cpp` stays
  cacheable; an exported `QT_RCC_SOURCE_DATE_OVERRIDE` or `SOURCE_DATE_EPOCH` wins) and lowers the
  zstd level to 9.
- `cmake-configure` uses `qt-cmake`, except Android, which passes its Qt toolchain to plain CMake.
  Every caller names a preset.
- Windows Debug builds use `lld-link` when available (`QGC_USE_LLD_LINK`). Release keeps `link.exe`, because
  lld-link cannot link IPO (`/GL`) objects.
- The Windows Debug test leg links the release Qt and C++ runtime (`QGC_USE_RELEASE_QT`). With the debug ones its tests
  took over four times as long as on Linux, whose Qt is always a release build.
- All Windows matrices must use the same MSVC generation (`test_cmake_presets.py`).

## Tests

See [test/README.md](../../test/README.md#running-tests) for how tests run and
[reporting.md](reporting.md#test-results-and-coverage) for results. Per platform:

- `test-phase` runs Unit and Integration for Linux Debug (coverage, ASan + UBSan, TSan), macOS Debug, and
  Windows Debug.
- Every platform package runs `QGroundControl --simple-boot-test`, which includes the
  [GStreamer self-test](../../src/VideoManager/GStreamer/README.md#boot-self-test) and, on Android,
  the USB serial self-test.
- Sanitizer options come from CTest (`cmake/QGCTest.cmake`) and override the shell environment.
  `Linux-sanitizers` and `Linux-tsan` exclude `NoSanitizer`, and `Linux-tsan` also `NoThreadSanitizer`.
  They are separate builds: ThreadSanitizer can't be combined with ASan.
- Manual Linux coverage dispatches also run the `Network|Flaky` tests, which can fail the job.
- Reproduce a Linux lane with `cmake --workflow --preset Linux-sanitizers` (or `Linux-tsan`,
  `Linux-coverage`).
- Windows (not the cross build), macOS and Linux arm64 Release run the portable utility tests
  (`QGC_BUILD_PORTABLE_TESTS=ON`, label `Portable`).
- `windows.yml`'s `debug-tests` job is the only coverage of `cmake/GStreamer`'s Windows script
  branches. It uses WARP (`QSG_RHI_PREFER_SOFTWARE_RENDERER=1`) because runners have no GPU.

## Platform Notes

**Boot-test failures (desktop).** `verify_executable.py` prints captured stacks on a hang and names
a crash by signal or NTSTATUS; see [`actions/README.md`](../actions/README.md#action-notes) for the
diagnostics artifacts. On Windows, a build tree boots with only the shipped GStreamer plugins:
loading the whole SDK hung or crashed QGC.

### macOS

- Debug builds arm64 only and runs tests; only the universal Release leg packages the DMG, with
  the official GStreamer SDK
  ([details](../../src/VideoManager/GStreamer/README.md#macos--windows--ios)).
- Signing and notarization run only on non-PR Release builds in `mavlink` repositories or forks
  that set `MACOS_SIGNING_IDENTITY`; otherwise the DMG is unsigned.
- "Apple refuses to notarize for this account": the account holder must accept the current developer
  agreement at <https://developer.apple.com/account>, or the app-specific password was revoked.
- The bundle audit (`macho_bundle_audit.py`) requires every library to resolve inside the bundle or
  to `/usr/lib` or `/System`; Homebrew, framework, or build-machine paths fail it. So does a file
  built for a newer macOS than the bundle's `LSMinimumSystemVersion`.

### iOS

- Builds a Release device bundle and a Debug x86_64 simulator bundle. The simulator stays x86_64
  because Qt's FFmpeg has no arm64 simulator slice. It runs under Rosetta on an Apple silicon
  runner, so the boot test picks a simulator runtime that supports x86_64.
- `ios_boot_test.py` retries boot, install, and silent-launch failures once on a fresh device, and a
  GStreamer self-test that stalled far past its own time limit; other QGC failures are not retried. Logs are in the `ios-boot-test` artifact.

### Windows

- Debug symbols: `master` and `Stable*` runs keep the Release PDB for 90 days as
  `symbols-<installer>`; a release tag's goes to its GitHub Release. A crash dump needs the PDB of
  the same build.
- Installer verification is `deploy/windows/verify-installer.ps1`. `pe_dependency_audit.py` fails
  on a DLL that is neither shipped nor in System32 (the MSVC runtime must be in `bin/`).
- Pull requests package an uncompressed installer (`QGC_NSIS_COMPRESS=OFF`), because NSIS compresses on
  one core for over two minutes. Its size says nothing about a release's, so only the contents are
  compared with `master`'s.

### Linux

- The `appimage-distros` job boots the x86_64 AppImage in Ubuntu 24.04 and Debian 13 containers
  (the oldest its glibc 2.38 allows) with no GStreamer, Qt, or GSettings schemas installed, so the
  AppImage must bring its own.
- Both architectures' AppImages, and the custom build's, also fail when a bundled file needs a library
  that is neither bundled nor on every desktop, or a newer glibc, libstdc++ or libgcc than Ubuntu
  24.04 has (`appimage_abi_audit.py`). A boot misses libraries that load on demand, and no container
  boots the aarch64 AppImage.
- The coverage leg runs `just translations --check`, which fails on `tr()` calls `lupdate` cannot
  extract (no `Q_OBJECT` or `Q_DECLARE_TR_FUNCTIONS`, outside a class, or through an object).
- `custom-plugin` job: a separate Debug build of `custom-example` (different global definitions),
  running Unit tests except `StockUI`. It is also the only build with `QGC_GST_ENABLE_GPU_PATHS=OFF`.
- ClusterFuzzLite runs on PRs only, with the seed corpus, so a reproducible crash fails the PR even
  if it predates it.
- Its images are Ubuntu 24.04, which the Qt that the compression fuzzers link needs. The image that
  runs them has no Qt, so `build.py` ships the libraries they load beside them.

### Android

- Legs: Linux (primary), macOS and Windows (neither on PRs), and a Linux emulator smoke test. PRs build
  `arm64-v8a` only.
- `android_apk_check.py` requires 16 KB `PT_LOAD` alignment on 64-bit ABIs (Google Play needs it),
  packaged dependencies for each `DT_NEEDED`, and `zipalign -P 16`.
- The emulator APK (not published) runs the boot test through the initial cache
  `android-emulator-test/boot-test.cmake`, since a release APK ignores `am start` arguments. It
  also fails on a crash during exit (`Platform::skipStaticDestructorsAtExit` exists to prevent one).
- The Linux leg runs Android Lint and the Java unit tests.
- The JDK is the Temurin archive pinned at `tools.jdk` in `build-config.json`, from its GitHub
  release or else the copy `mirror-jdk.yml` keeps in S3, not from the Adoptium API. A bump changes
  the tag and its digests; the mirror fills on the `master` push.
- `master` pushes also build an App Bundle. It is neither published nor sent to the Play Store.

## Docker

- One `deploy/docker/Dockerfile` builds every variant in `deploy/docker/variants.json`. Base images
  come from the ECR Public mirror, so PRs, which do not log in to Docker Hub, avoid its pull limit.
  aarch64 cross-compiles (no QEMU).
- The build container runs unprivileged, with no extra capability, device, or security option
  (`tools/tests/deploy/test_deploy_scripts.py` enforces this), so `entrypoint.py` sets `APPIMAGE_EXTRACT_AND_RUN=1`.
- x86_64 Linux variants build a `.deb`, `.rpm`, or `.pkg.tar.zst`, validated by
  `tools/ci/packaging/validate_native_package.py --install`. Only Ubuntu 24.04 also builds an AppImage.
- A PR builds Ubuntu 24.04 and Android; toolchain, package, and dependency changes build every
  variant (`needs_full_matrix` in `plan_docker_builds.py`).
- Non-PR runs generate and Grype-scan SBOMs.
- Only upstream pushes publish builder images: `master` and `Stable*` to GHCR, `v*` tags to Docker
  Hub (`resolve_push_target()`).
- Caching: [caching.md](caching.md#other-caches).

## Dev Container

`devcontainer.yml` builds the `devcontainer` target natively for amd64 and arm64, smoke-tests it,
and opens it through `devcontainer.json`. Only upstream pushes publish `ghcr.io/mavlink/qgc-dev`:
`latest` from `master`, and `vX.Y.Z` from a [release tag](#release-tags) on a `Stable*` branch.
`.devcontainer/devcontainer.json` reuses the published layers as a build cache. Pull requests scan
the image only when they change `scan-image`, `install_anchore_tool.py`, or the Grype or Syft pin.

## Quick Start

`quick-start.yml` runs the developer guide's `just setup` in a bare Ubuntu container, so a package missing
from `just deps` fails there. It uses no caches, as on a first setup.

## VM Builds

- `vm-builds.yml` builds in Multipass and Vagrant VMs on the `linux-x64-vm-builder` pool when VM
  provisioning inputs change. A PR builds them only for changes to `deploy/multipass/`,
  `deploy/vagrant/`, or their CI setup; shared setup scripts, presets, and pins build them after
  the merge, and [Quick Start](#quick-start) tries those on the PR. RunsOn reads
  `.github/runs-on.yml` from the default branch, so a PR cannot test a change to it.
- **Multipass** must run as root (snap confinement), which also means sources and the AppImage pass
  through root's home. The job is `continue-on-error` but still shows a failed check, so a snap
  store outage is allowed (`--allow-store-outage`) and skips the build.
- **Vagrant** failures fail the workflow. Reproduce locally:

  ```sh
  uv run --frozen --project tools python deploy/vagrant/run_vagrant.py install
  OUTPUT_DIR=artifacts uv run --frozen --project tools python deploy/vagrant/run_vagrant.py
  ```

- To rebuild inside a provisioned guest, as user `vagrant`:
  `BUILD_DIR="$HOME/shadow_build" python3 /vagrant/deploy/multipass/build_in_vm.py --skip-dependencies`

## Code Analysis

- `analysis.yml` runs on PRs and `master` pushes over one path list (no schedule). A dispatch runs
  one of `clazy`, `clang-tidy`, `iwyu`, or `qmllint`.
- PRs get up to four shards, one per 50 estimated compilation units; configuration changes scan
  everything. Header changes include dependents via `clang-scan-deps`.
- Compiler analysis builds only `qgc-analysis-headers`; it does not compile or link QGC.
  A dispatched `qmllint` does a full build; on PRs it runs after the build of the coverage leg in
  `linux.yml`, on the changed QML files. The sanitizers run in `linux.yml` too.
- cppcheck is a job of its own on PRs: it needs no build and scans `src/` in seconds.
- clang-tidy is a PyPI wheel pinned by version and SHA-256 in `build-config.json`
  (`analysis.clang_tidy_*`). Clazy and `clang-scan-deps` follow `llvm_version`.
- Warnings are advisory; errors, missing tools, invalid databases, and timeouts fail the job.
  Manual IWYU runs are advisory. Every `| tee` step must use `shell: bash` for pipefail
  (`test_workflow_shells.py`).
- Checks: [check policy](../../tools/analyzers/README.md#check-policy). PR comments:
  [reporting.md](reporting.md#build-results). Profiling (`profile_checks`):
  [`tools/analyzers/README.md`](../../tools/analyzers/README.md).

## Lint, Docs, and Security Workflows

- **pre-commit**: the `required`, `required-wip`, and `optional` jobs have no path filters and
  check changed files ([categories and hooks](../../tools/README.md#pre_commitpy)). A changed lint
  config or locked tool version rechecks everything it governs. Python and workflow linting
  (including actionlint and zizmor) are hooks, not separate workflows.
- **Docs**: checks English internal links, then builds all locales with `BRANCH_NAME` as the site
  base, matching the directory `deploy-docs` publishes to. VitePress is pinned to a 2.0 prerelease
  because 1.x blocks patched Vite updates. Doxygen runs weekly, and on PRs only for config changes.
- **Check Links** (lychee) fails only PRs. Legacy URL exceptions in `tools/configs/lychee.toml`
  expire on their review date.
- **Translations**: the `qt-translation-placeholders` hook fails only on new or changed TS
  messages, so legacy defects do not block imports.
- **Dependency Review** fails a PR that adds a high or critical advisory, and validates the Gradle
  wrapper.
- **CodeQL** scans Actions, Java/Kotlin, and Python, not C++. It stays on `ubuntu-latest`:
  `ubuntu-22.04` runs often hung.
- **Bot PRs**: PRs opened with `GITHUB_TOKEN` start no workflows, so `lupdate.yml`,
  `px4-metadata.yml`, and Crowdin use the `PX4BUILDBOT_ACCESSTOKEN` secret. If it is missing,
  checks never report until someone pushes to the branch or closes and reopens the PR.

## Releases and Signing

The maintainer procedure (tag forms, what each publishes, verification, hazards) is the
[Release Checklist](../../docs/en/qgc-dev-guide/release_branching_process.md). This section covers
the CI mechanics.

### Release tags

- Workflows trigger on `vX.Y.Z` tags only, cut on `Stable*` branches. Every workflow a release tag
  starts first checks that the tag is on an `origin/Stable*` branch; otherwise nothing is built,
  drafted, or published. `master` markers such as `v5.2.0-dev` set version numbers only.
- A tag push starts a 20% Play Store production rollout (`master` pushes do a beta release),
  uploads to TestFlight, pushes builder images to Docker Hub, and runs `release.yml`. The store
  steps are skipped when their secrets are unset.
- **Only a push uploads to a store.** A dispatch on a tag builds signed packages and keeps them as
  workflow artifacts; [Publish Builds](#publish-builds) ignores it. To repeat a failed store
  upload, re-run the failed job of the push run.
- **Do not re-push a tag.** It queues a second run that publishes to stores and registries again.
- `release.yml` drafts the GitHub Release with git-cliff notes (preview with
  `just release-notes vX.Y.Z`; dispatch with the `tag` input for an older tag). It never changes an
  existing release. A maintainer publishes it, after Publish Builds has attached the packages.
- Release builds use no compiler or moc cache ([caching.md](caching.md#release-tags)).

### Publish Builds

`publish.yml` is the only workflow that publishes packages; build workflows hold no AWS
credentials. It publishes `master`, `Stable*` branches, and release tags once Linux, Windows,
MacOS, and Android have all finished for the commit.

| Target                    | What gets it                                             |
| ------------------------- | -------------------------------------------------------- |
| `daily` GitHub prerelease | `master`                                                 |
| S3 `builds/<ref>/`        | `master`, `Stable*`, release tags (`mavlink` owner only) |
| S3 `latest/`              | Release tags, unless `latest/` holds a newer version     |
| The tag's GitHub Release  | Release tags                                             |

**Trust.** A `workflow_run` run uses the default branch's workflow and `tools/`, never the built
branch's code. Artifacts are only data: each package must match its `.sha256` and carry a build
provenance attestation from its workflow, ref, and commit; only names `master` allows become a
path or key. A dispatch from another branch is always a dry run.

**What the checks do not prove** is that a `Stable*` branch and tag are meant to be a release.
Anyone with write access can create a `Stable*` branch with its own workflows and tag it, and it
is published, to `latest/` too if the version is highest. Only rulesets restricting who creates
`Stable*` branches and `v*` tags prevent this; upstream had none on 2026-11-12.

#### Which commits publish

- A release tag needs `success` from all four workflows. A branch also accepts `failure`, so a job
  that builds no package (emulator boot test, unit tests) does not block publishing; each package
  must still come from a job that passed.
- `cancelled`, `timed_out`, `skipped`, and other conclusions need a re-run. A job that times out
  waiting for a runner is reported as `cancelled`.
- A branch run that lacks a package ends green with "nothing to publish yet" and names it. Re-run
  the build's failed jobs to publish. The same gap in a run that passed fails the publish.
- A target never goes back to an older commit, and a newer commit that passed on every platform
  wins. After a `Stable*` history rewrite, the run fails until someone deletes the target's record.
- A run whose tag has since been moved or deleted publishes nothing.
- Only `push` runs count.

#### Operating it

Runs are listed as "_workflow_ completed for _ref_" or "Publish _ref_". To publish by hand:

```sh
gh workflow run publish.yml -f ref=<branch or tag>
```

| Input                     | Effect                                                                              |
| ------------------------- | ----------------------------------------------------------------------------------- |
| `-f commit=<40-char SHA>` | Branches: publish this commit instead of the newest finished one                    |
| `-f dry_run=true`         | Decide, download, and verify; write nothing                                         |
| `-f force_latest=true`    | Tags: replace whatever `latest/` holds, including a newer release                   |
| `-f force_release=true`   | Tags: replace files on a published (not [immutable](#release-immutability)) release |

The force inputs work only when dispatched from `master`. A dispatch also republishes what a
target already holds, which is how to publish rebuilt packages.

- Publishing jobs fail independently. **Re-run failed jobs** works for three days, while the
  `publish-set` artifact is kept.
- Build artifacts expire after 30 days. After that the publish fails as "no package artifact". For
  a branch, re-run all jobs of the build. **Do not re-run a tag's builds**: they would upload to
  the stores and push images again; follow the Release Checklist to publish from `builds/<tag>/`.
- Each target has its own concurrency group with `queue: max`. GitHub cancels the 101st queued job;
  dispatch its commit.
- A build job that was not given a job id marks its package without one, and the publish fails;
  re-run the build.
- S3 never deletes. A package a later release line drops stays in `builds/<ref>/` or `latest/`;
  delete it and its `.sha256` by hand.
- Forks publish nothing, except a dry run, unless the repository variable
  `QGC_PUBLISH_DAILY_RELEASE` is `true`, which gives them a daily release and release assets (not
  S3). They must keep [release immutability](#release-immutability) off.

#### Daily release

`daily_release.py` updates one prerelease on the `daily` tag in place. It moves the tag forward,
swaps assets, and writes the notes (which record the commit and each run's conclusion) last. The
notes, not the tag, keep older commits out. If GitHub refuses the tag move, the job warns and
publishes anyway. As of 2026-11-12 the move had not been exercised under upstream's _Tag
Protection_ ruleset.

- In a clone, plain `git pull` leaves a stale `daily` tag; use `git fetch --tags --force`.
- To reset the tag (normally unnecessary), an administrator must disable or bypass _Tag
  Protection_, delete the `daily` release and tag, and run `gh workflow run publish.yml -f ref=master`.
  Check [immutability](#release-immutability) is off first.

#### S3 records and CloudFront

Each S3 directory has a `published.json` (ref, commit, files, builds), written last. It is read
anonymously from the bucket's public URL (not CloudFront, which can be stale).

- A 403 or 404 means "nothing published". A record that exists but is not public looks the same;
  the job reads its own record back after upload and fails if it cannot. **Restore public access
  before publishing anything else.** Otherwise an older commit could overwrite a newer one.
- `latest/` without a record is not treated as empty; its job fails until the record is
  [seeded](#seeding-the-latest-record) or you use `force_latest`.
- `latest/` is ordered by version, not commit. A patch release on an older line goes only to
  `builds/<tag>/`. The same tag moved to another commit does replace it.
- After an upload, `aws_upload.py invalidate` sends `/builds/<ref>/*` or `/latest/*`. A failed
  invalidation fails the job though the files are correct; re-running failed jobs sends it again
  (a hand-started run uploads again first). The first 1,000 paths a month per AWS account are free.

#### GitHub Release assets

`release_assets.py` attaches packages, `.sha256` files, AppImage `.zsync` files, and the Windows
installers' debug symbols to the tag's draft release, which the README's download buttons and the
AppImage updater use.

- A **published** release is only checked: the job fails if a file is missing or differs. Fix it
  with `force_release`. An immutable release cannot be fixed; the files are in `builds/<tag>/`.
- It never creates a release. If the tag has none, run `release.yml` and re-run the job.
- A re-run build of a published release therefore fails here, leaving the release unchanged.

Upstream AppImages embed `gh-releases-zsync` update information that points at the latest release,
so a daily build's updater fetches the latest stable version. `publish_set.py` checks each
`.zsync` header against its AppImage.

#### Checking and stopping a publish

Nothing switches Publish Builds on: on `mavlink/qgroundcontrol` it publishes as soon as it is on
`master`, with no repository variable.

```sh
gh run list --workflow publish.yml --limit 10
gh release view daily --repo mavlink/qgroundcontrol
gh api repos/mavlink/qgroundcontrol/releases/tags/daily --jq .immutable   # must be false
curl -fsS https://qgroundcontrol.s3.us-west-2.amazonaws.com/builds/master/published.json
```

Stop it with `gh workflow disable publish.yml --repo mavlink/qgroundcontrol`, and
`gh run cancel <run id>` for one already running; the next publish repairs a half-done one.
Re-enable with `gh workflow enable publish.yml`. Builds that completed while it was disabled are
not replayed; the next build or a dispatch publishes the newest commit. Dry-run before disabling
(a disabled workflow is not expected to accept dispatches).

#### Release immutability

GitHub's _immutable releases_ setting (Settings > General > Releases) locks each release **at
publication**: its files and tag cannot change. If the release is deleted, the tag name can never
be reused. Turning the setting off does not unlock releases already locked.

- **Keep it off** where Publish Builds updates a daily release (upstream and opted-in forks).
- Check it (needs admin read access, so no job can):
  `gh api repos/mavlink/qgroundcontrol/immutable-releases` must show `"enabled":false`.
- Upstream turned it off on 2026-11-12. v5.1.0 and v5.1.2 to v5.1.5 remain immutable.
- If it is on again for a stable release, the draft must have all its files before publishing.
- If `daily` is ever published while it is on, the job fails. Turn the setting off, delete the
  release and tag (bypassing _Tag Protection_), then choose a **new tag name**. Change `DAILY_TAG`
  in `tools/ci/publish/daily_release.py`, then search for `daily` in: that script's docstring,
  `tools/ci/README.md`, `publish.yml`'s head comment, this file, `.github/ci-overview.md`, the
  Release Checklist's _Daily Builds_ section, `cmake/modules/Git.cmake`,
  `cmake/tests/run_git_configure_depends_test.cmake`, `tools/tests/ci/publish/test_daily_release.py`, and
  `tools/tests/ci/publish/test_publish_decide.py`. Saved `releases/download/daily/` links break.

#### AWS setup

Bucket `qgroundcontrol` (`us-west-2`), served directly and through CloudFront. Only the
`s3-builds` and `s3-latest` jobs use AWS.

| Secret                                       | Use                                             |
| -------------------------------------------- | ----------------------------------------------- |
| `AWS_ROLE_ARN`                               | Role assumed through OIDC (preferred; upstream) |
| `AWS_ACCESS_KEY_ID`, `AWS_SECRET_ACCESS_KEY` | IAM user keys, used only when the role is unset |
| `AWS_DISTRIBUTION_ID`                        | CloudFront distribution to invalidate           |

Without credentials the jobs warn, upload nothing, and pass. The bucket must accept
`public-read` ACLs and answer 403 or 404 for missing keys. Permission policy (no read, list, or
delete on `builds/` or `latest/`):

```json
{
  "Version": "2012-10-17",
  "Statement": [
    {
      "Sid": "UploadPublicFiles",
      "Effect": "Allow",
      "Action": ["s3:PutObject", "s3:PutObjectAcl"],
      "Resource": ["arn:aws:s3:::qgroundcontrol/builds/*", "arn:aws:s3:::qgroundcontrol/latest/*"]
    },
    {
      "Sid": "InvalidateCloudFront",
      "Effect": "Allow",
      "Action": "cloudfront:CreateInvalidation",
      "Resource": "arn:aws:cloudfront::<account>:distribution/<AWS_DISTRIBUTION_ID>"
    },
    {
      "Sid": "MirrorDependencies",
      "Effect": "Allow",
      "Action": ["s3:GetObject", "s3:PutObject", "s3:PutObjectAcl"],
      "Resource": [
        "arn:aws:s3:::qgroundcontrol/dependencies/gstreamer/*",
        "arn:aws:s3:::qgroundcontrol/dependencies/jdk/*"
      ]
    }
  ]
}
```

`MirrorDependencies` is for `mirror-gstreamer.yml` and `mirror-jdk.yml`, which use the same role.
Without `s3:GetObject` there they silently re-upload every file.

**Trust policy.** Publish Builds always presents `refs/heads/master`, even when publishing a tag or
`Stable*` branch. `Stable_V5.1` still uploads from its own build jobs, so keep its two subjects
while releases are made from it:

```json
{
  "Version": "2012-10-17",
  "Statement": [
    {
      "Effect": "Allow",
      "Principal": {
        "Federated": "arn:aws:iam::<account>:oidc-provider/token.actions.githubusercontent.com"
      },
      "Action": "sts:AssumeRoleWithWebIdentity",
      "Condition": {
        "StringEquals": {"token.actions.githubusercontent.com:aud": "sts.amazonaws.com"},
        "StringLike": {
          "token.actions.githubusercontent.com:sub": [
            "repo:mavlink/qgroundcontrol:ref:refs/heads/master",
            "repo:mavlink/qgroundcontrol:ref:refs/heads/Stable_V5.1",
            "repo:mavlink/qgroundcontrol:ref:refs/tags/v5.1.*"
          ]
        }
      }
    }
  ]
}
```

Newer `Stable*` branches need no entry. `Stable_V5.0` and `Stable_V4.4` use static keys only,
which upstream lacks, so they upload nothing. AWS matches `aud` and `sub` only, not
`job_workflow_ref`.
`runner-images.yml` uses a separate role, `RUNS_ON_AMI_ROLE_ARN`
([runner images](../runner-images/README.md)).

**Approval gate** (not enabled): adding `environment: release` to `s3-latest` would require
approval for `latest/` only (not `builds/<tag>/`, stores, or images). It changes the OIDC subject
to `repo:mavlink/qgroundcontrol:environment:release`, so create the environment and update the
trust policy first.

**Check the public read** (anyone can run this). The first must print `200`; the second `200`, or
`403`/`404` before the first publication:

```sh
base=https://qgroundcontrol.s3.us-west-2.amazonaws.com
curl -sS -o /dev/null -w '%{http_code}\n' "$base/builds/master/QGroundControl-x86_64.AppImage.sha256"
curl -sS -o /dev/null -w '%{http_code}\n' "$base/builds/master/published.json"
```

To inspect the role without assuming it, an administrator can run (not tried against upstream):

```sh
role=<the ARN in AWS_ROLE_ARN>
bucket=arn:aws:s3:::qgroundcontrol
aws iam simulate-principal-policy --policy-source-arn "$role" \
  --action-names s3:PutObject s3:PutObjectAcl \
  --resource-arns "$bucket/builds/master/published.json" "$bucket/latest/published.json" \
  --query 'EvaluationResults[].[EvalActionName,EvalResourceName,EvalDecision]' --output text
aws iam simulate-principal-policy --policy-source-arn "$role" \
  --action-names cloudfront:CreateInvalidation \
  --resource-arns "arn:aws:cloudfront::<account>:distribution/<AWS_DISTRIBUTION_ID>" \
  --query 'EvaluationResults[].[EvalActionName,EvalDecision]' --output text
aws iam get-role --role-name <the role's name> --query Role.AssumeRolePolicyDocument
```

**Failures.** These affect only the S3 jobs, not GitHub releases.

| Message                                                   | Cause and fix                                                                                           |
| --------------------------------------------------------- | ------------------------------------------------------------------------------------------------------- |
| `Not authorized to perform sts:AssumeRoleWithWebIdentity` | Trust policy lacks the `master` subject or audience, or wrong role ARN                                  |
| `cannot read https://.../published.json`                  | S3 error (re-run) or the object is not a record (rewrite it, see [seeding](#seeding-the-latest-record)) |
| `S3 upload failed`, `AccessDenied`                        | Missing `s3:PutObject` or `s3:PutObjectAcl`, or the bucket refuses public ACLs                          |
| `was uploaded but cannot be read back`                    | **Restore public access now**, then re-run the job                                                      |
| `CloudFront ... not invalidated`                          | Missing `cloudfront:CreateInvalidation` or wrong `AWS_DISTRIBUTION_ID`; re-run failed jobs              |
| Warning: no credentials or distribution configured        | The secret is unset                                                                                     |

#### Seeding the latest/ record

`latest/` held a release uploaded before Publish Builds existed. Until it has a
`published.json`, the `S3 latest/` job fails for every release tag (`builds/<tag>/` still
publishes).

**Seed again after every release from a branch that still uploads for itself** (`Stable_V5.1`).
It overwrites `latest/` whatever its version and writes no record or `.sha256` files, so the
record goes stale. Delete by hand any old `.sha256` files that no longer match. (`Stable_V5.0`
would too, with static keys upstream lacks.) Publish Builds also attaches no packages to those
releases; add them to the draft by hand before publishing.

Seed the release that `latest/` **serves now** (not the one being released); on 2026-11-12 that
was v5.1.5. Confirm with
`curl -fsS https://qgroundcontrol.s3.us-west-2.amazonaws.com/latest/QGC.version.txt` and
`gh release view --repo mavlink/qgroundcontrol --json tagName,publishedAt`. Needs `s3:PutObject`
and `s3:PutObjectAcl` on `latest/published.json`. `seed` only prints the record:

```sh
python3 tools/ci/publish/aws_upload.py seed --tag vX.Y.Z \
  --commit "$(git rev-list -n 1 vX.Y.Z)" > published.json
aws s3 cp published.json s3://qgroundcontrol/latest/published.json --acl public-read
curl -fsS https://qgroundcontrol.s3.us-west-2.amazonaws.com/latest/published.json
```

`curl` must print the record. Then re-run the failed job (within three days). The seed lists no
files, so compare `aws s3 ls s3://qgroundcontrol/latest/` with the first promotion's summary.

Alternatively, only for the newest release:
`gh workflow run publish.yml -f ref=vX.Y.Z -f force_latest=true`.

**Never delete `latest/published.json`** to get a release through; every later release would stop.

#### Changing the published packages

The publisher runs `master`'s `tools/qgc_tools/build_artifacts.py`: `PUBLISHED_BUILDS` (what
`master` marks) and `RETIRED_BUILD_NAMES` (what a supported `Stable*` branch still marks). A branch
is checked for completeness against its own copy of `PUBLISHED_BUILDS`.

- **Add** (on `master`, one change):
  1. Add it to `PUBLISHED_BUILDS` with its workflow. The name must match `_PUBLIC_NAME` and its
     artifact must pass `is_distributable_artifact`.
  2. On the `attest-and-upload` step, set `publish` and `job-id: ${{ job.check_run_id }}`
     (`test_published_builds.py` enforces both).
  3. If the workflow marked nothing before, add it to `publish.yml`'s `workflows:` and to
     `REQUIRED_WORKFLOWS` in `publish_decide.py`.
  4. Add it to the user guide's download page and the
     [Release Checklist](../../docs/en/qgc-dev-guide/release_branching_process.md) file lists.

  **Never mark a package on a branch before `master` lists its name**: every publish of that
  branch fails.
- **Remove**: stop marking it and move the name to `RETIRED_BUILD_NAMES` while a supported
  `Stable*` branch builds it, or that branch's releases fail.
- **Rename**: add the new and retire the old. Old files stay on S3 and old links keep serving
  them, so update links and delete the files.

### TestFlight

PR and branch builds of `ios.yml` are unsigned. A release tag signs an App Store IPA and its push
run uploads it; a hand-started run keeps it as an artifact. If any of the following except the
bundle ID is missing, the tag builds an unsigned IPA and skips TestFlight with a notice.

- Variables: `APPSTORE_BUNDLE_ID` (default `org.mavlink.qgroundcontrol`), `APPSTORE_TEAM_ID`,
  `APPSTORE_ISSUER_ID`, `APPSTORE_API_KEY_ID`, `APPSTORE_PROVISIONING_PROFILE_NAME`.
- Secrets: `APPSTORE_API_PRIVATE_KEY` (PKCS#8 `.p8`), `APPSTORE_CERTIFICATES_FILE_BASE64`
  (base64 Apple Distribution `.p12`), `APPSTORE_CERTIFICATES_PASSWORD`.

### Secrets on pull requests

Same-repository PRs, including Renovate's, can read repository secrets while running PR code. So
signing and registry secrets resolve empty on `pull_request`: Android signs with a debug keystore,
macOS is unsigned, and Docker does not log in to Docker Hub. Keep new secrets gated the same way.
Store uploads run for pushes only, docs deploys for push, tag, or dispatch, and AWS credentials
exist only in [Publish Builds](#publish-builds) and infrastructure workflows.
