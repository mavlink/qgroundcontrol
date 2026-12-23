# CI Notes: Caching

How CI caches are keyed, who may save them, and why. The `cache` and `save-build-cache` actions are
indexed in [`actions/README.md`](../actions/README.md), their scripts in
[`tools/ci/README.md`](../../tools/ci/README.md#script-index).

## Backends and Planning

- Two separate backends: GitHub's cache, and RunsOn's
  [S3 cache backend](https://runs-on.com/docs/performance/caching/actions/) for upstream RunsOn
  jobs. Matching keys and paths cannot bridge them.
- S3 needs the RunsOn proxy and its original GitHub endpoint, so a configured bucket alone (or a
  Windows stack before RunsOn 3.1) keeps GitHub limits. `cache_backend.py` detects this from a
  JavaScript action, because shell steps do not see the cache URLs. Only S3 backends also cache
  uv/Python (`UV_PYTHON_PREFERENCE=only-managed`, so uv caches its own CPython).
- `cache_plan.py` resolves the save policy, scope, keys, and cache environment once per job.
  Default-branch pushes, schedules, and manual runs share the `shared` scope; PRs use
  `pr-<number>`. `pull_request_target` never saves under the default `save-cache: auto`.
- Compiler, moc, CPM, and workspace Qt caches use workspace-relative paths, so keys match across
  hosted and RunsOn checkouts.
- There are no cache-warming builds, so a warm default-branch cache is not guaranteed.
- Post-job saves must read environment values, not composite step outputs, which are gone by then
  (`test_cache_contracts.py::test_post_job_saves_read_no_inputs_or_step_outputs_of_their_composite_action`).

## Compiler and Moc Caches

`save-build-cache` saves once per job, after a successful build or analysis autogen and before
packaging, tests, or scanners can fail. Docker saves when its build report confirms compilation.

Who saves (with the default `save-cache: auto`):

| Run | GitHub storage | S3 |
| --- | --- | --- |
| Pull request | Compiler and moc caches as a snapshot only, and configure-check results; no CPM or GStreamer SDK saves. Restores its own snapshot, else the default branch's | Saves to its PR scope, forks included |
| Merge queue | No saves (the ref is deleted, so nothing could restore them) | No saves |
| Other events | Saves | Saves |

- PR copies in GitHub's cache would evict shared entries, so a PR whose snapshot upload fails saves
  nothing. Without snapshots, a PR that changes compile flags compiled from scratch on every push:
  25 to 44 minutes for the macOS Release leg, which takes 5 when warm.
- A PR skips a compiler or moc save when the build missed that cache fewer than 20 times
  (`PR_SAVE_MIN_MISSES`), because each save uploads an archive of up to several GB.
- Before a save, ccache objects and moc entries that the build did not use are dropped
  (`UNUSED_ENTRY_SECONDS`), for Docker builds' objects in the container. One macOS build uses about
  0.5 GB of what had grown to a 3 GB archive, and a restore reads only the newest one.
- **Snapshots (GitHub storage only)**: `build_cache_artifact.py` keeps compiler/moc snapshots as
  workflow artifacts, outside the cache quota, so other cache writes cannot evict them.
  - Retention is seven days (one day left PRs cold whenever master was quiet);
    [cleanup](#cleanup) deletes superseded ones.
  - Restores require the same workflow, source repository, branch, and event class; new branches
    can also use a trusted default-branch snapshot, and PRs restore the default branch's.
  - Names include platform, build type, variant, key suffix, and scope, but not the config hashes
    in cache keys.
  - On errors or timeouts the restore warns and falls back to the dependency cache.
- **Budgets on GitHub storage** (`ci_cache_budget`): 3 GB for Windows, coverage, and sanitizer
  builds; 2 GB for other Debug and macOS builds; 1 GB otherwise. S3 uses the `ccache.conf` ceiling.
  Coverage's 3 GB is a trial: compare hits, evictions, and transfer time on warm runs.
- A job restores its own leg's moc cache (build type, variant, and key suffix) before another
  leg's, whose moc arguments mostly differ. `MOCCACHE_MAX_SIZE` defaults to 1G, several builds'
  worth; a `miss-cache-evicted` row in the job summary's moc events means it is too small.
- macOS passes the installed ccache binary to CMake, so Homebrew discovery cannot pick another.
- Configure-check results (`check_include_file` and similar) ride in the ccache archive under
  `qgc-configure-checks/` (`cmake/modules/CheckResultCache.cmake`). They are salted with the CPM
  fingerprint, runner image, installed system packages, and include paths, because probes of
  system headers can change without a toolchain or flag change. In a Docker build, the packages are
  the image's, including those unpacked into the aarch64 sysroot. sccache pilot legs rerun the checks.
  - A pull request also saves them on their own (`configure-checks-v1-*`, a few KB): most save no
    compiler cache, so one that edits a dependency, preset, or pin reran every check on each push.
    Jobs with `save-cache: false`, such as analysis shards after the first, only restore them.

## Release Tags

A `vX.Y.Z` tag, pushed or dispatched, compiles without a compiler or moc cache (`builds_release` in
`cache_plan.py`). Other refs, including `Stable*` branches and markers such as `v5.2.0-dev`, cache
as usual.

- No restore or save: compiler and moc keys, snapshots, the sccache pilot, and saved
  configure-check results are off
  (`test_cache_contracts.py::test_a_release_tag_plan_skips_every_compiler_and_moc_cache_step`).
- `CCACHE_DISABLE=1` and `MOCCACHE_DISABLE=1` run the real compiler and moc, also inside Docker.
  The job summary shows `off: release tag`. Leftover cache directories are removed.
- Still restored, because each is keyed by its content and a tag can restore only what its own ref
  or the default branch saved: CPM sources, the GStreamer SDK, Qt, apt downloads, Gradle User Home
  (S3 only; its libraries ship in the APK), uv and CMake/Ninja tool caches, and Docker layers. CPM,
  GStreamer, and Gradle contents are trusted as restored, not hashed again.
- Every release build is therefore a cold build, several times slower than a warm one.

## sccache Pilot

Off by default. Setting the repository variable `QGC_COMPILER_CACHE` to `sccache` moves the two
`linux.yml` Release legs (not coverage, sanitizers, or other workflows) from the ccache archive to
[sccache](https://github.com/mozilla/sccache) on RunsOn's S3 cache bucket. Delete the variable to
return to ccache.

- `runs-on/action` (`sccache: s3`) exports the bucket, region, and prefix
  `cache/sccache/<repository id>/<os>-<arch>/v1`, which the stack's cache lifecycle expires.
  Without the bucket (GitHub-hosted runners) the job warns and keeps ccache. moccache is unchanged.
- Every branch shares the prefix, so PRs only read it; other runs write. RunsOn's branch-scoped
  `remote_cache: sccache` (3.6.0+) would let PRs write their own entries.
- CMake disables precompiled headers under sccache: it keys a GCC PCH by preprocessed text, which
  omits macro definitions, so a stale PCH can be reused
  ([mozilla/sccache#2562](https://github.com/mozilla/sccache/issues/2562)). This slows cold builds.
- With remote storage, sccache preprocesses every source before lookup (about 0.4 s of CPU per
  hit), which offsets the archive transfer it removes.
- **To evaluate**: set the variable and dispatch `linux.yml` twice on one commit (the second run
  measures warm hits). Compare Build step and job durations and the job summary's sccache
  statistics with recent ccache runs. sccache reaches S3 directly, so RunsOn's Magic Cache traffic
  line omits it.

## CPM and GStreamer SDK Caches

- **CPM** keys are immutable dependency fingerprints (`cpm_helper.py`): CMake files that declare a
  dependency, option defaults, presets, `build-config.json`, the CPM modules,
  `GitSparseCheckout.cmake`, and patches. Ordinary build-script edits reuse the default branch's
  snapshot.
  - Only Release jobs save. PR and branch Release jobs first try an exact restore of the shared
    snapshot and skip their own copy when it exists.
  - Debug legs restore their platform's Release snapshot. `cache-key-suffix` splits keys (Android
    legs), which fall back to the unsuffixed sources.
  - A managed runner image's CPM seed fills an empty cache when its fingerprint matches.
  - Bump `CPM_KEY_PREFIX` when a dependency's checkout shrinks or its directory layout changes:
    restore keys otherwise carry the old content into every later archive.
  - ArduPilot's parameter metadata lives here too: `qgc_git_sparse_checkout()` checks out only the
    parameter definitions of the pinned commit.
- **GStreamer SDKs** have separate immutable caches (macOS, Windows, Android, iOS). Keys cover the `gstreamer` section of `build-config.json` (except the
  plugin allowlist), `cmake/GStreamer/Packages.cmake`, `Acquire.cmake`, and `acquire/`. They hold
  extracted trees without the downloaded archives. Each Android leg has its own copy, because it
  extracts only its ABIs. The macOS Release leg saves and the Debug leg
  restores
  (`test_cache_contracts.py::test_macos_legs_share_the_gstreamer_sdk_cache_the_release_leg_saves`).

## Other Caches

| Cache | Key and save rules |
| --- | --- |
| Qt SDKs (incl. Android, not iOS) | Host, target, arch, version, and a digest of modules, archive subset, and (except aqt) installer. Not saved for a reused preinstalled SDK, a fork PR, or a Copilot session |
| apt `.deb`s | Distro, arch, month, package-list hash (`apt-debs-…`; a `category` install has its own family). Copilot sessions cannot save and use the `copilot-apt-debs` artifact ([runners.md](runners.md#copilot-agent-environments)) |
| GStreamer built from source (`gstreamer-ubuntu-24.04-…`) | `build-gstreamer`, for `linux.yml`'s Release and sanitizer legs, keyed on architecture, `build-config.json`, and `build_gstreamer.py`'s sources. Release tags build it without the cache. The other Linux jobs use the system's |
| Gradle User Home | S3 backend only, because on GitHub's cache it evicted compiler caches (#14474). PRs save too. `build-setup` restores it before CPM and Qt: hashing `**/*.gradle*` afterwards fails on Windows at `android_openssl`'s directory symlinks |
| Grype vulnerability database | S3 backend only, because Anchore publishes a new 240 MB one each day. The digest is the key (`grype-db-v6-…`). A scan starts from the newest copy and uses it, up to 5 days old, when Anchore's server fails |
| pre-commit (`prek-v1-*`) | prek hook environments keyed on `.pre-commit-config.yaml`, with fallback. A push that misses prepares every hook except TruffleHog and the Renovate validator, then saves; PRs only restore |
| lychee | `.lycheecache`, three-day entries; fork PRs only restore |
| Docker BuildKit layers | `type=gha,version=2`, scoped by variant and target; on RunsOn stored in S3 through [Magic Cache](https://runs-on.com/docs/performance/caching/docker/). PRs don't export |
| Docker application builds | The shared `cache` action with keys per image variant and compiler. The workspace mount exposes `.cache/{ccache,moccache,CPM}`; only cache budgets, the eviction age, statistics settings, release-tag disables, and the configure-check results' location and salt are forwarded from the host |
| Code Analysis results | Saved by `master` pushes, restored read-only elsewhere. Keys cover tool, arguments, config, compile commands, and dependency contents. Failures are never stored; entries unused for 14 days or beyond 256 MiB are pruned. To force a recompute, bump `analysis-results-v1` |

Not cached on purpose. When GitHub's 10 GB is full, every new cache evicts another, so one there
must save more time than the caches it pushes out (#14474):

| Not cached | Why |
| --- | --- |
| iOS Qt kits (`UNCACHED_TARGETS` in `install_qt.py`) | They install in the 1-2 minutes their restore took, and held 4.5 GB, which evicted master's macOS GStreamer and Android CPM caches |
| uv/Python and Gradle on GitHub's backend | They evict compiler caches; S3 has room for them |
| Android SDK and NDK, npm packages | Dropped in #14474 to leave room for the compiler caches |
| Android emulator and system image | Downloads in under a minute, and the boot test was cancelled in each run that restored them |
| Android emulator AVD | Quick to create, and a saved snapshot can fail to load on another CPU type |
| Flatpak, the Windows debug shell | Manual runs only, so a cache would usually be evicted before its next use |
| Compiler and moc caches of a release tag | [Release tags](#release-tags) build everything from source |

## Cleanup

`cache-cleanup.yml` (`gh_cache_cleanup.py`) runs every six hours, when a PR closes, and on demand.
It cleans GitHub storage only, not RunsOn's S3.

- **Scheduled**: above the storage threshold, evicts least recently used archives but protects the
  latest default-branch generation of each build and dependency cache family, prek, and lychee,
  and spares caches under 1 MiB. At any size it drops superseded PR compiler, moc, and
  configure-check caches.
- **PR closed**: deletes every cache under `refs/pull/<number>/merge`.
- **Manual**: dry run by default (`dry-run: false` deletes). `mode: wipe` covers every cache of the
  selected branch, or of all branches.

Every prune also deletes superseded compiler-cache snapshot artifacts, using the job's
`actions: write` so build jobs need no delete permission. As of November 2026 only listing and
selection had been run against upstream, not deletion.

- Keeps the newest two (`KEEP_SNAPSHOTS`) per artifact name and restore group (workflow, branch,
  repository, event class). A restore reads only the newest; the other covers a re-run of its
  producer, an in-flight restore, and manual removal of a bad snapshot.
- Matches only `compiler-cache-v2-<sha256>` names; no other upload may use them
  (`test_cache_contracts.py::test_only_the_snapshot_upload_takes_a_name_the_cleanup_deletes`).
- Looks back 48 hours (`SNAPSHOT_LOOKBACK_HOURS`); anything older expires by retention.
- Lists everything before deleting. A failed or incomplete listing or run lookup fails the job with
  nothing deleted.
