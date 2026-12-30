# QGC tooling domains

Reusable repository policy; CLI and platform entry points call it.

- `build_artifacts.py`: which artifacts are distributable or publishable packages, and their publish
  metadata.
- `build_profile.py`: Ninja log and Clang time-trace hotspot summaries.
- `incremental_build.py`: what Ninja builds again after a change.
- `build_errors.py`: extracts the errors that explain a failed configure or build.
- `compiler_cache.py`: ccache statistics.
- `cmake_configure.py`: configure-preset and local compiler selection, and `qt-cmake` invocation.
- `configure_inputs.py`: hashes of what a configure depends on outside CMake, which key caches of its results.
- `python_env.py`: locked dependency profiles and environment resolution.
- `docker_variants.py`: the Docker variant manifest and builder-image push target.
- `release_tag_check.py`: whether a tag is a `vX.Y.Z` release tag on a `Stable*` branch.

This package may import `common`, but not `setup`, `analyzers`, `generators`, `terrain`, or `translations`,
and `common` must not import it. After changing these boundaries, run `cd tools && lint-imports`.
