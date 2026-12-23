# syntax=docker/dockerfile:1
# Single source for the QGC builder images. Pick a variant with --target:
#   docker build -f deploy/docker/Dockerfile --target linux       .   # native x86_64/arm64 AppImage
#   docker build -f deploy/docker/Dockerfile --target linux-cross .   # aarch64 cross
#   docker build -f deploy/docker/Dockerfile --target android     .   # Android APK
# run_docker.py / plan_docker_builds.py drive --target + build-args; non-Ubuntu
# Linux variants reuse the `linux` target with base/bootstrap/backend overridden.

# ---------- base: shared bootstrap for every variant ----------
# Digest-pinned for reproducibility (re-resolve via `docker buildx imagetools
# inspect` when bumping); BASE_REF/SETUP_BASE overridden for non-Ubuntu distros.
# Official images come from their ECR Public mirror (same digests as Docker Hub),
# so anonymous pulls are not held to Docker Hub's anonymous pull limit.
ARG BASE_REF=public.ecr.aws/docker/library/ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391
ARG TARGETARCH
FROM ${BASE_REF} AS base

ENV DEBIAN_FRONTEND=noninteractive
ENV LANG=en_US.UTF-8 LANGUAGE=en_US:en LC_ALL=en_US.UTF-8
ENV PATH="/opt/qgc-venv/bin:${PATH}"
ENV QGC_PYTHON_ENV=/opt/qgc-venv QGC_TOOLS_PROJECT=/opt/qgc-tools

# Minimal shell bootstraps for system packages needed before Python is available.
COPY deploy/docker/lib/ /usr/local/lib/qgc/

# SETUP_BASE picks the bootstrap (apt/dnf/pacman); APT_EXTRA adds variant
# packages (e.g. "gcc-12 g++-12" on 22.04 for full C++20; apt only).
ARG SETUP_BASE=setup-base.sh
ARG APT_EXTRA=""
# SETUP_BASE is interpolated into a shell path; whitelist it to block traversal.
RUN case "${SETUP_BASE}" in \
        setup-base.sh|setup-base-dnf.sh|setup-base-pacman.sh) ;; \
        *) echo "Invalid SETUP_BASE: ${SETUP_BASE}" >&2; exit 1 ;; \
    esac && \
    APT_EXTRA="${APT_EXTRA}" sh "/usr/local/lib/qgc/${SETUP_BASE}"

# Optional compiler pin (22.04 needs gcc-12 for full C++20). Written to the login
# env so it applies at entrypoint cmake-configure time; empty = distro default.
ARG CC_PIN=""
ARG CXX_PIN=""
RUN if [ -n "${CC_PIN}" ]; then \
        printf 'export CC=%s\nexport CXX=%s\n' "${CC_PIN}" "${CXX_PIN}" \
            > /etc/profile.d/qgc-toolchain.sh; \
    fi

# Locked Python environment for generators, Qt installation, and build tools. uv installs the
# Python named in .python-version, the same on every variant, under /opt: its default directory is
# in root's home, which the entrypoint's non-root user cannot read.
COPY --from=ghcr.io/astral-sh/uv:0.13.15 /uv /usr/local/bin/uv
ENV UV_PYTHON_INSTALL_DIR=/opt/qgc-python
COPY tools/.python-version /opt/qgc-tools/
RUN uv python install --no-bin --project /opt/qgc-tools
COPY tools/pyproject.toml tools/uv.lock /opt/qgc-tools/
RUN UV_PROJECT_ENVIRONMENT=/opt/qgc-venv uv sync \
        --project /opt/qgc-tools --managed-python \
        --group scripts --group qt --group build \
        --no-default-groups --no-install-project --frozen && \
    /opt/qgc-venv/bin/python -c "import jinja2, defusedxml, lxml, fastcrc" && \
    /opt/qgc-venv/bin/aqt --help >/dev/null
# Debian's /etc/profile resets PATH for non-root login shells, such as the entrypoint's; keep the locked tools first.
RUN echo 'export PATH=/opt/qgc-venv/bin:$PATH' > /etc/profile.d/qgc-venv.sh

# Version config and the Qt installer (read_config + install_qt import _bootstrap, common, qgc_tools and
# setup.qt_installer from /tmp/tools; it extracts with the venv's CMake).
# Copied before the slow Qt layer so editing package lists doesn't bust Qt cache. /tmp/.github mirrors
# the repository layout, so the tools find build-config.json by their usual parent-directory search.
COPY .github/build-config.json /tmp/.github/
COPY tools/setup/read_config.py tools/setup/install_qt.py /tmp/tools/setup/
COPY tools/setup/qt_installer/ /tmp/tools/setup/qt_installer/
COPY tools/_bootstrap.py /tmp/tools/
COPY tools/common/ /tmp/tools/common/
COPY tools/qgc_tools/ /tmp/tools/qgc_tools/

# --system so it applies to the mapped runtime UID (containers run --user).
RUN git config --system --add safe.directory /project/source && \
    mkdir -p /project/source /project/build
WORKDIR /project/build

# Login shell so /etc/profile.d/*.sh (Qt paths, toolchain pins) are sourced.
SHELL ["/bin/bash", "-lc"]

# ---------- linux: native x86_64 or arm64 desktop build ----------
# DEP_PLATFORM selects the install_dependencies backend (debian = apt/Ubuntu &
# Debian; fedora = dnf; arch = pacman). Non-Ubuntu distros set it via build args.
FROM base AS linux
ARG DEP_PLATFORM=debian
# Persist for entrypoint.sh: Fedora/Arch builds skip the appimagelint compat check.
ENV QGC_DEP_PLATFORM=${DEP_PLATFORM}
# aqt serves arm64 desktop Qt under host linux_arm64, not linux.
RUN case "$(uname -m)" in \
        x86_64) qt_host=linux; qt_arch=linux_gcc_64; qt_dir=gcc_64 ;; \
        aarch64) qt_host=linux_arm64; qt_arch=linux_gcc_arm64; qt_dir=gcc_arm64 ;; \
        *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;; \
    esac && \
    python3 /tmp/tools/setup/install_qt.py install --from-config --host "${qt_host}" --target desktop --arch "${qt_arch}" --outdir /opt/Qt && \
    QT_VERSION=$(python3 /tmp/tools/setup/read_config.py --get qt.version) && \
    { echo "export QT_ROOT_DIR=/opt/Qt/${QT_VERSION}/${qt_dir}"; \
      echo 'export PATH=$QT_ROOT_DIR/bin:$PATH'; } > /etc/profile.d/qt.sh
COPY tools/setup/install_dependencies/ /tmp/tools/setup/install_dependencies/
COPY tools/setup/build_gstreamer.py /tmp/tools/setup/
COPY tools/setup/gstreamer/ /tmp/tools/setup/gstreamer/
# Non-empty builds build-config.json's gstreamer.version.sdk from source, which entrypoint.py configures with. Ubuntu
# 22.04 and Debian 12 need it: their own is older than gstreamer.version.minimum.
ARG BUILD_GSTREAMER=""
RUN python3 /tmp/tools/setup/install_dependencies --platform "${DEP_PLATFORM}" && \
    if [ -n "${BUILD_GSTREAMER}" ]; then \
        python3 /tmp/tools/setup/install_dependencies --platform "${DEP_PLATFORM}" --category gstreamer_build && \
        python3 /tmp/tools/setup/build_gstreamer.py --platform linux --work-dir /tmp/gstreamer --prefix /opt/gstreamer && \
        echo 'export GSTREAMER_ROOT_DIR=/opt/gstreamer' > /etc/profile.d/qgc-gstreamer.sh || exit 1; \
    fi && \
    rm -rf /var/lib/apt/lists/* /var/cache/dnf /var/cache/pacman/pkg /tmp/gstreamer /tmp/tools /tmp/.github
COPY deploy/docker/entrypoint.sh deploy/docker/entrypoint.py /
ENTRYPOINT ["/bin/bash", "-l", "/entrypoint.sh"]
CMD ["Release"]

# ---------- devcontainer: interactive, non-root development ----------
# Google publishes the Android NDK for x86_64 Linux hosts only, so only the amd64 image carries the
# JDK, the SDK and NDK, and a Qt kit per Android ABI; qgc-android selects one per command.
FROM linux AS devcontainer-android-amd64
COPY .github/build-config.json /tmp/.github/
COPY tools/_bootstrap.py /tmp/tools/
COPY tools/common/ /tmp/tools/common/
COPY tools/qgc_tools/ /tmp/tools/qgc_tools/
COPY tools/setup/install_android.py tools/setup/install_qt.py /tmp/tools/setup/
COPY tools/setup/qt_installer/ /tmp/tools/setup/qt_installer/
COPY tools/setup/install_dependencies/ /tmp/tools/setup/install_dependencies/
RUN python3 /tmp/tools/setup/install_dependencies --platform debian --category android && \
    python3 /tmp/tools/setup/install_android.py --accept-licenses --system-jdk \
        --sdk-root /opt/android-sdk --env-file /etc/profile.d/qgc-android.sh && \
    for kit in android_arm64_v8a android_armv7 android_x86_64; do \
        python3 /tmp/tools/setup/install_qt.py install --from-config --host all_os --target android --arch "${kit}" --outdir /opt/Qt || exit 1; \
    done && \
    rm -rf /var/lib/apt/lists/* /tmp/tools /tmp/.github

FROM linux AS devcontainer-android-arm64

# BuildKit sets TARGETARCH, and builds only the Android stage this platform uses.
# hadolint ignore=DL3006
FROM devcontainer-android-${TARGETARCH} AS devcontainer
# Code Analysis's pinned LLVM, clang-tidy and Clazy, so tools/analyze.py matches CI, and CI's
# pinned ccache ahead of the distribution's.
COPY .github/build-config.json /tmp/.github/
COPY tools/_bootstrap.py /tmp/tools/
COPY tools/common/ /tmp/tools/common/
COPY tools/qgc_tools/ /tmp/tools/qgc_tools/
COPY tools/setup/build_clazy.py tools/setup/install_analysis_tools.py /tmp/tools/setup/
RUN python3 /tmp/tools/setup/install_analysis_tools.py --prefix /opt/qgc-analysis && \
    ln -s /opt/qgc-analysis/env.sh /etc/profile.d/qgc-analysis.sh && \
    rm -rf /var/lib/apt/lists/*
COPY tools/setup/install_ccache.py /tmp/tools/setup/
RUN python3 /tmp/tools/setup/install_ccache.py --prefix /usr/local && \
    rm -rf /tmp/tools /tmp/.github
ENV PATH="/opt/qgc-analysis/clang-tidy/clang_tidy/data/bin:/opt/qgc-analysis/clazy/bin:/opt/qgc-analysis/llvm/bin:${PATH}"
COPY --chmod=755 deploy/docker/qgc-android.sh /usr/local/bin/qgc-android
ARG DEV_USER=vscode
ARG USER_UID=1000
ARG USER_GID=1000
SHELL ["/bin/bash", "-o", "pipefail", "-lc"]
# Ubuntu 24.04 already owns UID 1000; reuse that account instead of deleting it.
RUN if getent passwd "${USER_UID}" >/dev/null; then \
        existing_user=$(getent passwd "${USER_UID}" | cut -d: -f1); \
        usermod --login "${DEV_USER}" --home "/home/${DEV_USER}" --move-home "${existing_user}"; \
    else \
        getent group "${USER_GID}" >/dev/null || groupadd --gid "${USER_GID}" "${DEV_USER}"; \
        useradd --uid "${USER_UID}" --gid "${USER_GID}" --create-home --shell /bin/bash "${DEV_USER}"; \
    fi
ENV SHELL=/bin/bash
WORKDIR /workspaces/qgroundcontrol
USER ${DEV_USER}
ENTRYPOINT []
# A login shell reads /etc/profile.d, where Qt's environment is set up.
CMD ["/bin/bash", "-l"]

# ---------- linux-cross: aarch64 cross-compile (host tools + :arm64 sysroot) ----------
# Why this exists (CI already builds arm64 natively on ubuntu-24.04-arm):
#   - Local developer cross-builds without a target board / QEMU.
#   - Reproducible builds against a specific glibc/Qt without an arm64 runner.
FROM base AS linux-cross
LABEL org.opencontainers.image.documentation="deploy/docker/run_docker.py (variant: aarch64)"
# Host build tools (core category covers cmake/ninja/build-essential/git/rsync/...).
# Target libs come from the sysroot below, not install_dependencies.
COPY tools/setup/install_dependencies/ /tmp/tools/setup/install_dependencies/
RUN python3 /tmp/tools/setup/install_dependencies --platform debian --category core && \
    rm -rf /var/lib/apt/lists/*
# install_sysroot_aarch64.py does dpkg --add-architecture arm64, arch-pins the
# amd64 sources, and adds ports.ubuntu.com for arm64.
COPY deploy/docker/install_sysroot_aarch64.py /tmp/deploy/docker/install_sysroot_aarch64.py
RUN SYSROOT=/opt/sysroot python3 /tmp/deploy/docker/install_sysroot_aarch64.py && \
    rm -rf /tmp/deploy && \
    rm -rf /var/lib/apt/lists/*
ENV SYSROOT=/opt/sysroot
# Qt host (linux/linux_gcc_64) + target (linux_arm64/linux_gcc_arm64). aqt serves
# arm64 desktop under host_os=linux_arm64, not linux; versions from build-config.json.
RUN python3 /tmp/tools/setup/install_qt.py install --from-config --host linux --target desktop --arch linux_gcc_64 --outdir /opt/Qt && \
    python3 /tmp/tools/setup/install_qt.py install --from-config --host linux_arm64 --target desktop --arch linux_gcc_arm64 --outdir /opt/Qt && \
    QT_VERSION=$(python3 /tmp/tools/setup/read_config.py --get qt.version) && \
    { echo "export QT_HOST_PATH=/opt/Qt/${QT_VERSION}/gcc_64"; \
      echo "export QT_ROOT_DIR=/opt/Qt/${QT_VERSION}/gcc_arm64"; \
      echo 'export PATH=$QT_HOST_PATH/bin:$PATH'; } > /etc/profile.d/qt-cross.sh && \
    rm -rf /tmp/tools /tmp/.github
COPY deploy/docker/entrypoint.sh deploy/docker/entrypoint.py /
ENTRYPOINT ["/bin/bash", "-l", "/entrypoint.sh"]
CMD ["Release"]

# ---------- android: Android APK build (SDK/NDK + Qt android target) ----------
FROM base AS android
COPY tools/setup/install_dependencies/ /tmp/tools/setup/install_dependencies/
# Core build tools plus the build-config JDK; Qt's host tools need no desktop libraries.
RUN python3 /tmp/tools/setup/install_dependencies --platform debian --category android && \
    python3 /tmp/tools/setup/read_config.py --export bash > /etc/profile.d/qgc.sh && \
    rm -rf /var/lib/apt/lists/*

ENV ANDROID_SDK_ROOT=/opt/android-sdk
ENV ANDROID_HOME=$ANDROID_SDK_ROOT
COPY tools/setup/install_android.py /tmp/tools/setup/
# The profile script sorts before qgc.sh, whose PATH below uses its variables.
RUN python3 /tmp/tools/setup/install_android.py --accept-licenses --system-jdk \
        --sdk-root "$ANDROID_SDK_ROOT" --env-file /etc/profile.d/qgc-android.sh

ENV QT_PATH="/opt/Qt"
ENV QT_HOST="linux"
ENV QT_HOST_ARCH="linux_gcc_64"
ENV QT_HOST_DIR="gcc_64"
ENV QT_TARGET="android"
ENV QT_TARGET_ARCH_ARM64="android_arm64_v8a"
# aqtinstall: --arch=linux_gcc_64 but creates gcc_64/ dir.
RUN python3 /tmp/tools/setup/install_qt.py install --from-config --host "$QT_HOST" --target desktop --arch "$QT_HOST_ARCH" --outdir /opt/Qt && \
    python3 /tmp/tools/setup/install_qt.py install --from-config --host all_os --target "$QT_TARGET" --arch "$QT_TARGET_ARCH_ARM64" --outdir /opt/Qt --autodesktop && \
    . /etc/profile.d/qgc.sh && \
    echo "export QT_ROOT_DIR_ARM64=$QT_PATH/$QT_VERSION/$QT_TARGET_ARCH_ARM64" >> /etc/profile.d/qgc.sh && \
    echo "export QT_HOST_PATH=$QT_PATH/$QT_VERSION/$QT_HOST_DIR" >> /etc/profile.d/qgc.sh

RUN echo 'export PATH=$JAVA_HOME/bin:$QT_HOST_PATH/bin:$QT_ROOT_DIR_ARM64/bin:$PATH:$ANDROID_SDK_ROOT/tools:$ANDROID_SDK_ROOT/platform-tools:$ANDROID_SDK_ROOT/cmdline-tools/latest/bin:$ANDROID_BUILD_TOOLS_DIR:$ANDROID_NDK_ROOT' >> /etc/profile.d/qgc.sh

RUN rm -rf /tmp/tools /tmp/.github
COPY deploy/docker/entrypoint.sh deploy/docker/entrypoint.py /
ENTRYPOINT ["/bin/bash", "-l", "/entrypoint.sh"]
CMD ["Release"]
