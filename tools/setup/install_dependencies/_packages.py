"""Package list constants + selection helpers for all platforms."""

from __future__ import annotations

import re

PACKAGE_NAME_RE = re.compile(r"^[a-zA-Z0-9][a-zA-Z0-9.+-]*$")

DEBIAN_PACKAGES: dict[str, list[str]] = {
    "core": [
        "software-properties-common",
        "gnupg2",
        "ca-certificates",
        "appstream",
        "binutils",
        "build-essential",
        "ccache",
        "cmake",
        "file",
        "gdb",
        "gettext",
        "git",
        "libfuse2",
        "fuse3",
        "libtool",
        "locales",
        "mold",
        "nasm",
        "ninja-build",
        "patchelf",
        "pkgconf",
        "python3",
        "rsync",
        "unzip",
        "valgrind",
        "wget",
        "zsync",
    ],
    "qt": [
        "libatspi2.0-dev",
        "libfontconfig1-dev",
        "libfreetype-dev",
        "libgtk-3-dev",
        "libsm-dev",
        "libx11-dev",
        "libx11-xcb-dev",
        "libxcb-cursor-dev",
        "libxcb-glx0-dev",
        "libxcb-icccm4-dev",
        "libxcb-image0-dev",
        "libxcb-keysyms1-dev",
        "libxcb-present-dev",
        "libxcb-randr0-dev",
        "libxcb-render-util0-dev",
        "libxcb-render0-dev",
        "libxcb-shape0-dev",
        "libxcb-shm0-dev",
        "libxcb-sync-dev",
        "libxcb-util-dev",
        "libxcb-xfixes0-dev",
        "libxcb-xinerama0-dev",
        "libxcb-xkb-dev",
        "libxcb1-dev",
        "libxext-dev",
        "libxfixes-dev",
        "libxi-dev",
        "libxkbcommon-dev",
        "libxkbcommon-x11-dev",
        "libxrender-dev",
        "libunwind-dev",
        "libegl-dev",
        # Headless GL: xvfb gives ctest a virtual display so the offscreen plugin's
        # GLX path can create a Mesa llvmpipe context (see cmake_helper.py).
        "xvfb",
        "xauth",
        "libgl1-mesa-dri",
        "libglx-mesa0",
    ],
    "gstreamer": [
        "libgstreamer1.0-dev",
        "libgstreamer-plugins-bad1.0-dev",
        "libgstreamer-plugins-base1.0-dev",
        "libgstreamer-plugins-good1.0-dev",
        # Debug builds' MockLink RTSP test stream server (QGC_GST_RTSP_SERVER).
        "libgstrtspserver-1.0-dev",
        "libgstreamer-gl1.0-0",
        "gstreamer1.0-plugins-bad",
        "gstreamer1.0-plugins-base",
        "gstreamer1.0-plugins-good",
        "gstreamer1.0-plugins-ugly",
        "gstreamer1.0-gl",
        "gstreamer1.0-libav",
        "libblas3",
        "libopenblas0",
    ],
    "sdl": [
        "libusb-1.0-0-dev",
    ],
    "audio": [
        "libpulse-dev",
        # Backing lib for Qt's speechd TextToSpeech plugin so CPackDeb's
        # dpkg-shlibdeps resolves it into a runtime Depends instead of erroring.
        "libspeechd2",
        # The library and voices of Qt's flite TextToSpeech plugin, for the AppImage.
        "libflite1",
    ],
    "misc": [
        "libvulkan-dev",
        "libpipewire-0.3-dev",
    ],
    # GStreamer source builds (build_gstreamer.py): the toolchain, and the libraries its Linux Meson
    # options link, which it takes from the system. Configure fails without any one of them.
    # Excluded from the aggregate (desktop) set by get_packages.
    "gstreamer_build": [
        "build-essential",
        "pkg-config",
        "git",
        "flex",
        "bison",
        "nasm",
        "libglib2.0-dev",
        "libx11-dev",
        "libx11-xcb-dev",
        "libwayland-dev",
        "wayland-protocols",
        "libegl1-mesa-dev",
        "libgles2-mesa-dev",
        "libgl1-mesa-dev",
        "libdrm-dev",
        "libva-dev",
        "libjpeg-dev",
        "libvpx-dev",
        "libopenh264-dev",
        # The alsa and pulseaudio plugins.
        "libasound2-dev",
        "libpulse-dev",
    ],
    # Cerbero's Android GStreamer builds (build_gstreamer.py --platform android);
    # Cerbero bootstraps the NDK and target toolchain itself, and installs more packages with apt
    # as it does. It does not start without the distro module. Excluded from the aggregate set too.
    "gstreamer_build_android": [
        "python3-venv",
        "python3-distro",
        "git",
        "autoconf",
        "automake",
        "libtool",
        "pkg-config",
        "gettext",
        "bison",
        "flex",
        "cmake",
        "ninja-build",
    ],
    # Target-side libraries for the aarch64 cross sysroot. Single source for
    # deploy/docker/install_sysroot_aarch64.py, which apt-installs these with an
    # :arm64 tag. Excluded from the aggregate (native) set by get_packages.
    "cross_arm64": [
        "libc6",
        "libstdc++6",
        "libgcc-s1",
        "libudev-dev",
        "libinput-dev",
        "libdrm-dev",
        "libgbm-dev",
        "libgl-dev",
        "libgles-dev",
        "libegl-dev",
        "libvulkan-dev",
        "libfontconfig1-dev",
        "libfreetype-dev",
        "libglib2.0-dev",
        "libx11-dev",
        "libx11-xcb-dev",
        "libxext-dev",
        "libxfixes-dev",
        "libxcb1-dev",
        "libxcb-cursor-dev",
        "libxcb-glx0-dev",
        "libxcb-icccm4-dev",
        "libxcb-image0-dev",
        "libxcb-keysyms1-dev",
        "libxcb-randr0-dev",
        "libxcb-render0-dev",
        "libxcb-render-util0-dev",
        "libxcb-shape0-dev",
        "libxcb-shm0-dev",
        "libxcb-sync-dev",
        "libxcb-util-dev",
        "libxcb-xfixes0-dev",
        "libxcb-xinerama0-dev",
        "libxcb-xinput-dev",
        "libxcb-xkb-dev",
        "libxkbcommon-dev",
        "libxkbcommon-x11-dev",
        "libxi-dev",
        "libxrender-dev",
        "libxdamage-dev",
        "libxrandr-dev",
        "libdbus-1-dev",
        "libpulse-dev",
        "libasound2-dev",
        "libssl-dev",
        "libnss3-dev",
        "zlib1g-dev",
        "libicu-dev",
        "libpcre2-dev",
        "libgstreamer1.0-dev",
        "libgstreamer-plugins-base1.0-dev",
        "libgstreamer-plugins-bad1.0-dev",
        # Runtime plugin .so packages for the AppDir (the -dev packages above are link-only);
        # install verification needs base/good/bad (openh264) + gl (opengl) to match the native set.
        "gstreamer1.0-plugins-base",
        "gstreamer1.0-plugins-good",
        "gstreamer1.0-plugins-bad",
        "gstreamer1.0-gl",
        "libusb-1.0-0-dev",
        "libsdl2-dev",
    ],
}

# Installed only where the release packages them: apt-get aborts the whole install on an unknown
# name, and Debian 12/13 have no libgstreamer-plugins-good1.0-dev.
OPTIONAL_DEBIAN_PACKAGES: frozenset[str] = frozenset({"libgstreamer-plugins-good1.0-dev"})

# Fedora/RHEL (dnf), mirrors DEBIAN_PACKAGES. The gstreamer ugly plugins and the libavcodec
# with H.264 and H.265 come from RPM Fusion; installer uses --skip-unavailable so a missing
# optional plugin is OK.
FEDORA_PACKAGES: dict[str, list[str]] = {
    "core": [
        "dnf-plugins-core",
        "gnupg2",
        "ca-certificates",
        "appstream",
        "binutils",
        "gcc",
        "gcc-c++",
        "make",
        "ccache",
        "cmake",
        "file",
        "gdb",
        "gettext",
        "git",
        "fuse-libs",
        "fuse3",
        "libtool",
        "glibc-langpack-en",
        "mold",
        "nasm",
        "ninja-build",
        "patchelf",
        "pkgconf-pkg-config",
        "rpm-build",
        "python3",
        "rsync",
        "unzip",
        "valgrind",
        "wget",
        "zsync",
    ],
    "qt": [
        "at-spi2-core-devel",
        "fontconfig-devel",
        "freetype-devel",
        "gtk3-devel",
        "libSM-devel",
        "libX11-devel",
        "libX11-xcb",
        "libxcb-devel",
        "xcb-util-cursor-devel",
        "xcb-util-wm-devel",
        "xcb-util-image-devel",
        "xcb-util-keysyms-devel",
        "xcb-util-renderutil-devel",
        "xcb-util-devel",
        "libXext-devel",
        "libXfixes-devel",
        "libXi-devel",
        "libxkbcommon-devel",
        "libxkbcommon-x11-devel",
        "libXrender-devel",
        "libunwind-devel",
        "mesa-libEGL-devel",
        "mesa-libGL-devel",
    ],
    "gstreamer": [
        "gstreamer1-devel",
        "gstreamer1-plugins-base-devel",
        "gstreamer1-plugins-bad-free-devel",
        "gstreamer1-rtsp-server-devel",
        "gstreamer1-plugins-base",
        "gstreamer1-plugins-good",
        "gstreamer1-plugins-bad-free",
        "gstreamer1-plugins-ugly",
        "gstreamer1-libav",
        # RPM Fusion: Fedora's own libavcodec has no H.264 or H.265 decoder for the libav plugin.
        "libavcodec-freeworld",
        "blas",
        "openblas",
    ],
    "sdl": [
        "libusb1-devel",
    ],
    "audio": [
        "pulseaudio-libs-devel",
    ],
    "misc": [
        "vulkan-loader-devel",
        "pipewire-devel",
    ],
}

# Arch (pacman). Arch ships headers inside the runtime package, so there is no
# -dev/-devel split. base-devel (group) covers gcc/make/binutils/libtool/pkgconf.
ARCH_PACKAGES: dict[str, list[str]] = {
    "core": [
        "base-devel",
        "gnupg",
        "ca-certificates",
        "appstream",
        "ccache",
        "cmake",
        "file",
        "gdb",
        "gettext",
        "git",
        "fuse2",
        "fuse3",
        "mold",
        "nasm",
        "ninja",
        "patchelf",
        "python",
        "rsync",
        "unzip",
        "valgrind",
        "wget",
        "zsync",
    ],
    "qt": [
        "at-spi2-core",
        "fontconfig",
        "freetype2",
        "gtk3",
        "libsm",
        "libx11",
        "libxcb",
        "xcb-util-cursor",
        "xcb-util-wm",
        "xcb-util-image",
        "xcb-util-keysyms",
        "xcb-util-renderutil",
        "xcb-util",
        "libxext",
        "libxfixes",
        "libxi",
        "libxkbcommon",
        "libxkbcommon-x11",
        "libxrender",
        "libunwind",
        "libglvnd",
        "mesa",
    ],
    "gstreamer": [
        "gstreamer",
        "gst-plugins-base",
        "gst-plugins-base-libs",
        "gst-plugins-good",
        "gst-plugins-bad",
        "gst-plugins-ugly",
        "gst-libav",
        "gst-rtsp-server",
        "openblas",
    ],
    "sdl": [
        "libusb",
    ],
    "audio": [
        "libpulse",
    ],
    "misc": [
        "vulkan-icd-loader",
        "vulkan-headers",
        "pipewire",
    ],
}

# In the default set, but not needed to build and test QGC: AppImage packaging, debugging, Android's x86
# OpenSSL (nasm), what CI, the Docker images and the VMs use, and the build tools that tools/.venv
# has at their pinned versions. The "build" category leaves them out.
NOT_NEEDED_TO_BUILD = frozenset(
    {
        "appstream",
        "ccache",
        "cmake",
        "file",
        "fuse-libs",
        "fuse2",
        "fuse3",
        "gdb",
        "gettext",
        "libfuse2",
        "libtool",
        "nasm",
        "ninja",
        "ninja-build",
        "patchelf",
        "rpm-build",
        "rsync",
        "unzip",
        "valgrind",
        "wget",
        "zsync",
    }
)

# --platform's packages by category; macOS and Windows have none.
PACKAGE_TABLES: dict[str, dict[str, list[str]]] = {
    "debian": DEBIAN_PACKAGES,
    "fedora": FEDORA_PACKAGES,
    "arch": ARCH_PACKAGES,
    "macos": {},
    "windows": {},
}

# Categories outside the default (native desktop) set: target sysroots and GStreamer source-build
# deps (gstreamer_build and gstreamer_build_android).
_OPT_IN_CATEGORIES = ("cross_", "gstreamer_build")


def debian_jdk_package() -> str:
    """OpenJDK package for Gradle, at build-config's android.java_version."""
    from common.build_config import get_build_config_value

    version = get_build_config_value("android.java_version")
    if not version.isdigit():
        raise ValueError(f"android.java_version must be a JDK major version, got {version!r}")
    return f"openjdk-{version}-jdk"


def get_packages(platform: str, category: str | None = None) -> list[str]:
    """Return platform's packages for category, or its default set without a category.

    Debian's "android" is core plus Gradle's JDK. Qt's Android host tools link only QtCore, QtQml
    and QtNetwork, so the desktop Qt, GStreamer and audio libraries are not needed.
    "build" is the default set without NOT_NEEDED_TO_BUILD, for a developer's machine.
    """
    if platform == "debian" and category == "android":
        return [*DEBIAN_PACKAGES["core"], debian_jdk_package()]
    if category == "build":
        return [package for package in get_packages(platform) if package not in NOT_NEEDED_TO_BUILD]
    table = PACKAGE_TABLES[platform]
    if category:
        return list(table.get(category, []))
    return list(
        dict.fromkeys(
            package
            for name, packages in table.items()
            if not name.startswith(_OPT_IN_CATEGORIES)
            for package in packages
        )
    )


def get_debian_packages(category: str | None = None) -> list[str]:
    """Return get_packages("debian", category)."""
    return get_packages("debian", category)


def validate_extra_packages(packages: list[str]) -> list[str]:
    """Validate extra package names passed from CI inputs."""
    validated: list[str] = []
    for package in packages:
        if not PACKAGE_NAME_RE.match(package):
            raise ValueError(f"Invalid package name '{package}'")
        validated.append(package)
    return validated


__all__ = [
    "ARCH_PACKAGES",
    "DEBIAN_PACKAGES",
    "FEDORA_PACKAGES",
    "NOT_NEEDED_TO_BUILD",
    "OPTIONAL_DEBIAN_PACKAGES",
    "PACKAGE_NAME_RE",
    "PACKAGE_TABLES",
    "debian_jdk_package",
    "get_debian_packages",
    "get_packages",
    "validate_extra_packages",
]
