# CI Notes: Dependencies and Pinned Tools

Where versions are pinned and how they are updated. Step-by-step how-tos:
[adding a C++ or Python dependency and bumping a pinned tool](../ci-overview.md#add-a-c-dependency).

## Where Versions Live

| What | Pinned in |
| --- | --- |
| Qt, Android SDK/NDK and OpenSSL, Xcode, CMake and Ninja, GStreamer, AppImage tools, analysis toolchain, prebuilt CI tools | `.github/build-config.json` (schema: `.github/build-config.schema.json`) |
| C++ libraries | The `CPMAddPackage` call that fetches each (`VERSION` and `GIT_TAG`) |
| ArduPilot parameter metadata | A commit of its `main` branch in `src/FirmwarePlugin/APM/CMakeLists.txt` |
| Python packages | `tools/pyproject.toml` dependency groups, locked in `tools/uv.lock` |
| Python and uv | `tools/.python-version`; `[tool.uv] required-version` in `tools/pyproject.toml` |
| Lint tools | `.pre-commit-config.yaml` (`rev`), or the locked `lint` group for Ruff, Pyright, clang-format, and import-linter |
| GitHub Actions | Each `uses:` ([how](#github-actions)) |
| Docker base images | `deploy/docker/variants.json` (tag and digest) |

Reading and validating `build-config.json`:
[tools/README.md](../../tools/README.md#centralized-configuration). What each CMake pin feeds:
[cmake/README.md](../../cmake/README.md#conventions).

## CMake, Ninja, and Qt in CI

- CI build jobs use `build.cmake_version` and `build.ninja_version`, installed by `build-setup` with
  `lukka/get-cmake` after `setup-python` so they precede any CMake in `tools/.venv`.
  `install-dependencies` installs neither, nor ccache and mold, which `cache` pins.
- get-cmake resolves versions from the catalog in its release, so the CMake pin cannot exceed the
  action's version
  (`test_build_tools_contract.py::test_pinned_cmake_is_in_the_get_cmake_catalog_and_meets_the_minimum`).
- Local `just` recipes use the `build` group's CMake, Ninja, and just. Renovate updates that lock and
  the CI pin separately, so `test_cmake_version_alignment.py` ties only their major version.
- `qt-install` installs Qt with QGC's installer (`tools/setup/qt_installer`, standard library plus
  `cmake -E tar`); `QGC_QT_INSTALLER` selects the aqtinstall fallback. It needs CMake already
  installed ([tools/README.md](../../tools/README.md#qt-installer)).

## Python Groups in CI

`setup-python` installs the groups a job asks for (default `scripts`) from `tools/uv.lock`
([runners.md](runners.md#the-runners-python)). Group contents:
[tools/README.md](../../tools/README.md#python-environment).

- The Python test job and `just test-python` install `test`, `terrain`, `simulation`, and
  `release`; without them those tests skip
  (`test_ci_scripts_workflow.py::test_just_test_python_installs_the_dependency_groups_ci_does`).
- `test` also names `cmake` (version range left to `build`) because
  `tools/tests/test_validate_cmake_presets.py` needs the schema it ships.
- `dev` includes all groups but `terrain`, whose rasterio needs a platform wheel or a GDAL source
  build. The Pyright hook and `just test-python` name `terrain` themselves.
- `pre-commit.yml` installs `dev`; build jobs install `scripts`, plus `coverage` on the coverage leg.

## GitHub Actions

See the [reference policy](../actions/README.md#external-action-reference-policy): third-party
actions are pinned to a commit SHA with a version comment, GitHub's own to a version tag.

- **Updates**: Renovate replaces SHA and comment together, weekly, seven days after a release.
  A PR that changes a SHA but not its version means the tag was moved. The cooldown cannot be
  relied on to hold that back (Renovate dates a tag by its commit), so read the action's diff before
  merging.
- **Security fixes**: actions pinned by SHA get no Dependabot alert or Renovate security PR. The fix
  arrives with the weekly update; bump by hand to get it sooner.
- **Version comment**: use the most specific tag on the commit (`# v2.22.4`, not `# v2`), so a
  release, not a moved major tag, updates the pin. `google/clusterfuzzlite` publishes only `v1`, so
  each move of that tag arrives as a SHA-only change.
- **Adding or bumping by hand**: resolve a release tag with
  `gh api repos/<owner>/<repo>/commits/<tag> --jq .sha`, then write
  `uses: <owner>/<repo>[/<path>]@<sha> # <tag>`. With `git ls-remote`, use `'refs/tags/<tag>^{}'`;
  without `^{}` an annotated tag prints the tag object, not the commit. Where the major version is a
  branch (`runs-on/action`'s `v2`), use the release tag at its head.

## Renovate

Renovate (`.github/renovate.json`; each rule's `description` gives its reason) is the only update
bot. Dependabot only raises the security alerts behind Renovate's security fixes: **keep Dependabot
security updates turned off** in repository settings, or both bots open PRs.
`.github/dependabot.disabled.yml` is an ignored standby configuration; its header says how to switch
and what it would not cover.

### Schedule and behaviour

- One weekly grouped PR (before 06:00 UTC Monday), plus separate PRs for Android libraries and lock
  file maintenance. Renovate merges nothing. Major updates wait for approval on the Dependency
  Dashboard issue.
- Actions are adopted 7 days after release, Ninja after 30. Runner images and job containers in
  workflows are not updated.
- An open PR changes only inside the schedule and rebases only on conflict, since each push runs
  every platform pipeline. Tick the rebase checkbox to update sooner.
- Security fixes arrive at any time, all in one PR.

### Held for approval

- **CPM libraries** ship in the application, so each gets its own PR. Unversionable or deliberately
  held pins are listed in `test_renovate_cpm_pins.py`, which fails for a GitHub package neither
  tracked nor listed. ArduPilot's parameter repository updates weekly without approval.
- **Android toolchain** (Android Gradle Plugin, Gradle wrapper, Kotlin plugin, `androidx`): Qt's
  Android template pins these per Qt release, and newer ones can break it. Update them with Qt,
  following `<Qt>/<android kit>/src/android/templates/build.gradle` and `src/3rdparty/gradle`.
- **Pins with SHA-256 digests** (`build-config.json` `tools`, Android OpenSSL (held to the 3.5 LTS
  series), linuxdeploy, appimagetool, iOS CA bundle): Renovate changes only the version, so run
  `just update-tool <name>` on the PR's branch and push the digests. Dependency Review's
  `Verify Pinned Checksums` job fails until they match the published ones; most of these tools are
  not downloaded on PRs, so nothing else would.
- **iOS CA bundle** (`gstreamer.ca_bundle_url`, the trust root for `rtsps://` on iOS): Renovate reads
  dates from <https://curl.se/docs/caextract.html> and changes the URL; `just update-tool ca_bundle`
  sets the digest. Android takes its bundle from the GStreamer SDK.

### Not updated by Renovate

- appimagelint (only a rolling `continuous` release, so one reviewed build is pinned by digest) and
  the aqtinstall git pin.
- Other `build-config.json` values (Qt, Android SDK and NDK, Xcode, GStreamer, analysis toolchain):
  bump by hand. `just check-deps` and `just check-gstreamer` report newer releases;
  `just update-gstreamer <version>` writes a GStreamer version and checksums.

Ubuntu base images take digest updates only, because each variant is named for its release; a
base-image bump also updates the build args in `tools/tests/ci/planning/test_plan_docker_builds.py`.
`test_build_tools_contract.py::test_schema_requires_the_pins_and_renovate_tracks_them` keeps the
tracked `build-config.json` set in sync.
