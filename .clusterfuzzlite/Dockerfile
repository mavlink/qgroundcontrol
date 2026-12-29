FROM gcr.io/oss-fuzz-base/base-builder:v1

# The base image's own Python serves OSS-Fuzz's tooling. QGC's scripts run on the Python named in
# tools/.python-version: uv installs it under /opt and finds the pin from any directory below $SRC.
COPY --from=ghcr.io/astral-sh/uv:0.13.15 /uv /usr/local/bin/uv
COPY tools/.python-version $SRC/.python-version
ENV UV_PYTHON_INSTALL_DIR=/opt/qgc-python
RUN uv python install --no-bin "$(cat "$SRC/.python-version")"

COPY cmake/CustomOptions.cmake $SRC/qgroundcontrol/cmake/CustomOptions.cmake
COPY test/Fuzz $SRC/qgroundcontrol/test/Fuzz
COPY .clusterfuzzlite/read_mavlink_config.py $SRC/read_mavlink_config.py

RUN set -eux; \
    mavlink_repository="$(uv run --no-project python "$SRC/read_mavlink_config.py" "$SRC/qgroundcontrol/cmake/CustomOptions.cmake" GIT_REPO)"; \
    mavlink_ref="$(uv run --no-project python "$SRC/read_mavlink_config.py" "$SRC/qgroundcontrol/cmake/CustomOptions.cmake" GIT_TAG)"; \
    test -n "$mavlink_repository"; \
    test -n "$mavlink_ref"; \
    git init "$SRC/mavlink"; \
    git -C "$SRC/mavlink" fetch --depth=1 "$mavlink_repository" "$mavlink_ref"; \
    git -C "$SRC/mavlink" checkout --detach FETCH_HEAD; \
    git -C "$SRC/mavlink" submodule update --init --depth=1 pymavlink

# The compression and GPS fuzzers build without the application. They link Qt Core, which needs GLib, and the GPS ones
# Qt Network, which needs Brotli and Kerberos
# hadolint ignore=DL3008
RUN apt-get update \
    && apt-get install -y --no-install-recommends libbrotli1 libglib2.0-0t64 libgssapi-krb5-2 ninja-build \
    && rm -rf /var/lib/apt/lists/*
COPY .github/build-config.json $SRC/qgroundcontrol/.github/build-config.json
COPY tools/_bootstrap.py $SRC/qgroundcontrol/tools/_bootstrap.py
COPY tools/common $SRC/qgroundcontrol/tools/common
COPY tools/qgc_tools $SRC/qgroundcontrol/tools/qgc_tools
COPY tools/setup/install_qt.py $SRC/qgroundcontrol/tools/setup/install_qt.py
COPY tools/setup/qt_installer $SRC/qgroundcontrol/tools/setup/qt_installer
RUN set -eux; \
    config="$SRC/qgroundcontrol/.github/build-config.json"; \
    version="$(uv run --no-project python -c 'import json, sys; print(json.load(open(sys.argv[1]))["qt"]["version"])' "$config")"; \
    uv run --no-project python "$SRC/qgroundcontrol/tools/setup/install_qt.py" install --version "$version" \
        --arch linux_gcc_64 --archives "qtbase icu" --outdir /opt/qt; \
    ln -s "/opt/qt/$version/gcc_64" /opt/qt/current
ENV QT_ROOT_DIR=/opt/qt/current

COPY cmake/CompilerWarnings.cmake $SRC/qgroundcontrol/cmake/CompilerWarnings.cmake
COPY cmake/Helpers.cmake $SRC/qgroundcontrol/cmake/Helpers.cmake
COPY cmake/modules/CPM.cmake $SRC/qgroundcontrol/cmake/modules/CPM.cmake
COPY cmake/modules/CheckResultCache.cmake $SRC/qgroundcontrol/cmake/modules/CheckResultCache.cmake
COPY src/Utilities/Logging/Category $SRC/qgroundcontrol/src/Utilities/Logging/Category
COPY src/Utilities/Concurrency $SRC/qgroundcontrol/src/Utilities/Concurrency
COPY src/Utilities/FileSystem $SRC/qgroundcontrol/src/Utilities/FileSystem
COPY src/Utilities/Compression $SRC/qgroundcontrol/src/Utilities/Compression
COPY test/Utilities/Compression $SRC/qgroundcontrol/test/Utilities/Compression

COPY src/Utilities/Geo/GeographicLib.cmake $SRC/qgroundcontrol/src/Utilities/Geo/GeographicLib.cmake
COPY src/Utilities/Geo/Units $SRC/qgroundcontrol/src/Utilities/Geo/Units
COPY src/Utilities/IO $SRC/qgroundcontrol/src/Utilities/IO
COPY src/Utilities/Math $SRC/qgroundcontrol/src/Utilities/Math
COPY src/Utilities/Network/Client $SRC/qgroundcontrol/src/Utilities/Network/Client
COPY src/Utilities/Network/IO $SRC/qgroundcontrol/src/Utilities/Network/IO
COPY src/Utilities/Parsing/Wire $SRC/qgroundcontrol/src/Utilities/Parsing/Wire
COPY src/Utilities/Timing $SRC/qgroundcontrol/src/Utilities/Timing
COPY src/GPS/Core $SRC/qgroundcontrol/src/GPS/Core
COPY src/GPS/NTRIP/HTTP $SRC/qgroundcontrol/src/GPS/NTRIP/HTTP
COPY test/GPS/Core $SRC/qgroundcontrol/test/GPS/Core
COPY test/GPS/NTRIP/HTTP $SRC/qgroundcontrol/test/GPS/NTRIP/HTTP
COPY test/GPS/Standalone $SRC/qgroundcontrol/test/GPS/Standalone

COPY .clusterfuzzlite/build.py $SRC/build.py
COPY .clusterfuzzlite/build.sh $SRC/build.sh
WORKDIR $SRC/qgroundcontrol
