# ============================================================================
# QGroundControl Installation Configuration
# Handles platform-specific installation and packaging
# ============================================================================
# cmake-lint: disable=W0106
# Install-time scripts intentionally emit deferred variable references.

# Keep QGC install rules in Runtime so native packages exclude dependency
# development files.
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME Runtime)

include(InstallRequiredSystemLibraries)

set(QGC_APPIMAGE_UPDATE_INFORMATION
    ""
    CACHE STRING "AppImage update information passed to appimagetool; empty disables delta-update metadata"
)

# Note: Installer generation could be conditioned on Release builds
# if(QGC_BUILD_INSTALLER AND CMAKE_INSTALL_CONFIG_NAME MATCHES "^[Rr]elease$")

# ----------------------------------------------------------------------------
# Main Target Installation
# ----------------------------------------------------------------------------
install(
    TARGETS ${CMAKE_PROJECT_NAME}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    BUNDLE DESTINATION .
)

# ----------------------------------------------------------------------------
# Qt Deployment Script Generation
# ----------------------------------------------------------------------------
set(_deploy_tool_options_arg "")
set(_deploy_include_plugins "")

if(MACOS OR WIN32)
    if(MACOS)
        # Avoid walking build trees and dependency caches. macdeployqt accepts
        # multiple QML roots; custom overlays can introduce their own imports.
        list(APPEND _deploy_tool_options_arg "-qmldir=${CMAKE_SOURCE_DIR}/src" "-appstore-compliant" "-no-codesign")
        if(QGC_CUSTOM_BUILD)
            list(APPEND _deploy_tool_options_arg "-qmldir=${CMAKE_SOURCE_DIR}/${QGC_CUSTOM_DIR}")
        endif()
    endif()
    if(WIN32)
        # windeployqt and qt6_deploy_qml_imports both deploy QML plugins into qml/
        # and relock qtquick2plugin.dll; -no-quick-import lets CMake own QML deploy.
        list(APPEND _deploy_tool_options_arg "-no-quick-import")
    endif()
endif()

if(NOT ANDROID AND NOT IOS)
    set(_deploy_include_plugins INCLUDE_PLUGINS qoffscreen)
    if(LINUX)
        # Wayland platform plugin (libqwayland.so)
        list(APPEND _deploy_include_plugins qwayland)
    endif()
endif()

# QGC uses only Qt's SQLite driver. The other drivers' client libraries (libpq, OCI, ...) don't
# ship, so they could never load: on Linux they would trip CPackDeb's shlibdeps (the post-deploy
# strip below is the real guarantee there), on Windows CI's DLL dependency audit.
set(_deploy_exclude_plugins "")
if(LINUX OR WIN32)
    set(_deploy_exclude_plugins
        EXCLUDE_PLUGINS
        qsqlmysql
        qsqlpsql
        qsqlodbc
        qsqloci
        qsqlibase
        qsqlmimer
    )
    if(LINUX)
        # Qt's arm64 package has a GStreamer backend for Qt Multimedia, which uses FFmpeg by default. Its GStreamer
        # libraries (gstplay, gstphotography) don't ship, so it could not load.
        list(APPEND _deploy_exclude_plugins qtiff gstreamermediaplugin)
    endif()
endif()

qt_generate_deploy_qml_app_script(
    TARGET
    ${CMAKE_PROJECT_NAME}
    OUTPUT_SCRIPT
    _deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
    DEPLOY_USER_QML_MODULES_ON_UNSUPPORTED_PLATFORM
    DEPLOY_TOOL_OPTIONS
    ${_deploy_tool_options_arg}
    ${_deploy_include_plugins}
    ${_deploy_exclude_plugins}
)

# macdeployqt spawns install_name_tool/otool/strip thousands of times by bare name; the /usr/bin
# xcrun shims add ~6 ms per spawn, so resolve the active toolchain directly for the deploy, and
# batch install_name_tool's changes.
if(MACOS)
    install(
        CODE "
        include(\"${CMAKE_CURRENT_LIST_DIR}/DeferInstallNames.cmake\")
        set(_qgc_install_names_dir \"${CMAKE_BINARY_DIR}/install-names\")
    "
    )
    install(
        CODE [[
        set(_qgc_saved_path "$ENV{PATH}")
        execute_process(
            COMMAND xcrun --find install_name_tool
            OUTPUT_VARIABLE _qgc_install_name_tool
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE _qgc_xcrun_rc
            ERROR_QUIET
        )
        if(_qgc_xcrun_rc EQUAL 0 AND EXISTS "${_qgc_install_name_tool}")
            cmake_path(GET _qgc_install_name_tool PARENT_PATH _qgc_toolchain_bin)
            set(ENV{PATH} "${_qgc_toolchain_bin}:$ENV{PATH}")
            qgc_defer_install_names("${_qgc_install_name_tool}" "${_qgc_install_names_dir}")
        endif()
    ]]
    )
endif()

install(SCRIPT "${_deploy_script}")
message(STATUS "QGC: Qt deployment script: ${_deploy_script}")

if(MACOS)
    install(
        CODE [[
        set(ENV{PATH} "${_qgc_saved_path}")
        if(_qgc_xcrun_rc EQUAL 0 AND EXISTS "${_qgc_install_name_tool}")
            qgc_apply_install_names("${_qgc_install_name_tool}" "${_qgc_install_names_dir}" "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}")
        endif()
    ]]
    )
endif()

# Strip unused SQL-driver/TIFF plugins whose missing backing libs would abort
# CPackDeb's dpkg-shlibdeps. The default Runtime component makes this run for
# native package staging while excluding the separate AppImage component.
if(LINUX)
    install(
        CODE [[
        set(_qgc_prefix "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}")
        file(GLOB _qgc_strip_plugins
            "${_qgc_prefix}/plugins/sqldrivers/libqsqlmysql.*"
            "${_qgc_prefix}/plugins/sqldrivers/libqsqlpsql.*"
            "${_qgc_prefix}/plugins/sqldrivers/libqsqlodbc.*"
            "${_qgc_prefix}/plugins/sqldrivers/libqsqloci.*"
            "${_qgc_prefix}/plugins/sqldrivers/libqsqlibase.*"
            "${_qgc_prefix}/plugins/sqldrivers/libqsqlmimer.*"
            "${_qgc_prefix}/plugins/imageformats/libqtiff.*")
        if(_qgc_strip_plugins)
            message(STATUS "QGC: stripping unused Qt plugins from package: ${_qgc_strip_plugins}")
            file(REMOVE ${_qgc_strip_plugins})
        endif()
    ]]
    )
endif()

# Bundle cleanup after macdeployqt, which can't exclude plugins: drop the SQL drivers but SQLite, whose client
# libraries the bundle lacks, and the absolute LC_RPATHs that pkg-config link flags (the GStreamer SDK's) leave on the
# executable ahead of the bundle's, through which dyld would load the build machine's GStreamer instead.
if(MACOS)
    install(CODE "set(_qgc_bundle \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_PROJECT_NAME}.app\")")
    install(
        CODE [[
        file(GLOB _qgc_strip_plugins "${_qgc_bundle}/Contents/PlugIns/sqldrivers/libqsql*.dylib")
        list(FILTER _qgc_strip_plugins EXCLUDE REGEX "/libqsqlite\\.dylib$")
        if(_qgc_strip_plugins)
            message(STATUS "QGC: stripping unused Qt plugins from bundle: ${_qgc_strip_plugins}")
            file(REMOVE ${_qgc_strip_plugins})
        endif()

        cmake_path(GET _qgc_bundle STEM _qgc_app_name)
        set(_qgc_binary "${_qgc_bundle}/Contents/MacOS/${_qgc_app_name}")
        if(EXISTS "${_qgc_binary}")
            execute_process(
                COMMAND otool -l -arch all "${_qgc_binary}"
                OUTPUT_VARIABLE _qgc_load_commands
                COMMAND_ERROR_IS_FATAL ANY
            )
            string(REGEX MATCHALL "path /[^\n]+ \\(offset" _qgc_rpath_lines "${_qgc_load_commands}")
            set(_qgc_rpaths "")
            foreach(_qgc_line IN LISTS _qgc_rpath_lines)
                string(REGEX REPLACE "^path (.+) \\(offset$" "\\1" _qgc_rpath "${_qgc_line}")
                if(NOT _qgc_rpath MATCHES "^/(usr/lib|System)/")
                    list(APPEND _qgc_rpaths "${_qgc_rpath}")
                endif()
            endforeach()
            list(REMOVE_DUPLICATES _qgc_rpaths)
            foreach(_qgc_rpath IN LISTS _qgc_rpaths)
                message(STATUS "QGC: removing the build machine's LC_RPATH ${_qgc_rpath}")
                execute_process(
                    COMMAND install_name_tool -delete_rpath "${_qgc_rpath}" "${_qgc_binary}"
                    COMMAND_ERROR_IS_FATAL ANY
                )
            endforeach()
        endif()
    ]]
    )
endif()

# ============================================================================
# Platform-Specific Installation
# ============================================================================

# ----------------------------------------------------------------------------
# Android Installation
# ----------------------------------------------------------------------------
if(ANDROID)
    # Android deployment handled by Qt
    # get_target_property(QGC_ANDROID_DEPLOY_FILE ${CMAKE_PROJECT_NAME} QT_ANDROID_DEPLOYMENT_SETTINGS_FILE)
    # cmake_print_variables(QGC_ANDROID_DEPLOY_FILE)

    # ----------------------------------------------------------------------------
    # Linux Installation & AppImage Creation
    # ----------------------------------------------------------------------------
elseif(LINUX)
    include("${CMAKE_CURRENT_LIST_DIR}/RevisionFile.cmake")
    configure_file("${QGC_APPIMAGE_DESKTOP_ENTRY_PATH}" "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.desktop" @ONLY)
    install(FILES "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(
        FILES "${QGC_APPIMAGE_ICON_256_PATH}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps/"
        RENAME ${CMAKE_PROJECT_NAME}.png
    )
    install(
        FILES "${QGC_APPIMAGE_ICON_SCALABLE_PATH}"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps/"
        RENAME ${CMAKE_PROJECT_NAME}.svg
    )
    qgc_configure_revision_file("${QGC_APPIMAGE_METADATA_PATH}" "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.appdata.xml" QGC_APP_DATE)
    install(FILES "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.appdata.xml" DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo/")
    configure_file("${QGC_APPIMAGE_APPRUN_PATH}" "${CMAKE_BINARY_DIR}/AppRun" COPYONLY)

    # Non-fatal lint of the generated .desktop/appstream metadata: runs only when
    # the linters are present, so hosts without them aren't gated.
    find_program(QGC_DESKTOP_FILE_VALIDATE desktop-file-validate)
    if(QGC_DESKTOP_FILE_VALIDATE)
        execute_process(COMMAND "${QGC_DESKTOP_FILE_VALIDATE}" "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.desktop" RESULT_VARIABLE _qgc_desktop_lint)
        if(NOT _qgc_desktop_lint EQUAL 0)
            message(WARNING "QGC: desktop-file-validate reported issues for ${QGC_PACKAGE_NAME}.desktop")
        endif()
    endif()
    find_program(QGC_APPSTREAMCLI appstreamcli)
    if(QGC_APPSTREAMCLI)
        execute_process(COMMAND "${QGC_APPSTREAMCLI}" validate --no-net "${CMAKE_BINARY_DIR}/${QGC_PACKAGE_NAME}.appdata.xml" RESULT_VARIABLE _qgc_appstream_lint)
        if(NOT _qgc_appstream_lint EQUAL 0)
            message(WARNING "QGC: appstreamcli validate reported issues for ${QGC_PACKAGE_NAME}.appdata.xml")
        endif()
    endif()

    # Dedicated "appimage" component so `cmake --install` builds the AppImage but
    # CPack can exclude it (CPACK_COMPONENTS_ALL) and skip it during .deb/.rpm staging.
    install(
        CODE "
        set(CMAKE_PROJECT_NAME \"${CMAKE_PROJECT_NAME}\")
        set(CMAKE_PROJECT_VERSION \"${CMAKE_PROJECT_VERSION}\")
        set(QGC_PACKAGE_NAME \"${QGC_PACKAGE_NAME}\")
        set(QGC_BUILD_DIR \"${CMAKE_BINARY_DIR}\")
        set(CMAKE_SYSTEM_PROCESSOR \"${CMAKE_SYSTEM_PROCESSOR}\")
        set(QGC_APPIMAGE_UPDATE_INFORMATION \"${QGC_APPIMAGE_UPDATE_INFORMATION}\")
        set(QGC_LINUX_DISTRO_FAMILY \"${QGC_LINUX_DISTRO_FAMILY}\")
    "
        COMPONENT appimage
    )
    if(QGC_CREATE_APPIMAGE AND NOT CMAKE_CROSSCOMPILING)
        install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/install/CreateAppImage.cmake" COMPONENT appimage)
    endif()

    # Native package (.deb/.rpm via CPack, Arch via makepkg) is built by the
    # shared qgc-package dispatch at the end of this file.

    # ----------------------------------------------------------------------------
    # macOS Installation, Code Signing & DMG Creation
    # ----------------------------------------------------------------------------
elseif(MACOS)
    # macdeployqt ignores INCLUDE_PLUGINS — manually deploy offscreen plugin
    if(TARGET Qt6::QOffscreenIntegrationPlugin)
        install(FILES "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" DESTINATION "${CMAKE_PROJECT_NAME}.app/Contents/PlugIns/platforms")
    endif()

    install(CODE "set(QGC_STAGING_BUNDLE_PATH \"${CMAKE_BINARY_DIR}/staging/${CMAKE_PROJECT_NAME}.app\")")

    # Code signing
    option(QGC_MACOS_SIGN_WITH_IDENTITY "Sign macOS bundle with developer identity (requires signing env vars)" OFF)
    if(QGC_MACOS_SIGN_WITH_IDENTITY)
        message(STATUS "QGC: macOS bundle will be signed with developer identity")
        install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/install/SignMacBundle.cmake")
    else()
        message(STATUS "QGC: macOS bundle will be signed with ad-hoc signature")
        install(
            CODE "
            message(STATUS \"QGC: Signing macOS bundle (ad-hoc)\")
            execute_process(
                COMMAND codesign --deep --force -s - \"\${QGC_STAGING_BUNDLE_PATH}\"
                COMMAND_ERROR_IS_FATAL ANY
            )
            execute_process(
                COMMAND codesign --verify --deep --verbose=2 \"\${QGC_STAGING_BUNDLE_PATH}\"
                COMMAND_ERROR_IS_FATAL ANY
            )
        "
        )
    endif()

    find_program(CREATE_DMG_PROGRAM create-dmg)
    if(NOT CREATE_DMG_PROGRAM)
        message(STATUS "QGC: Fetching create-dmg tool via CPM")
        include(CPMPatchCache)
        set(_create_dmg_patch "${CMAKE_CURRENT_LIST_DIR}/create-dmg-wait-for-volume.patch")
        qgc_cpm_patch_cache_key(
            _create_dmg_cache_key
            GIT_REPOSITORY "https://github.com/create-dmg/create-dmg.git"
            GIT_TAG v1.2.3
            PATCHES "${_create_dmg_patch}"
        )
        CPMAddPackage(
            NAME create-dmg
            GITHUB_REPOSITORY create-dmg/create-dmg
            GIT_TAG v1.2.3
            CUSTOM_CACHE_KEY "${_create_dmg_cache_key}"
            DOWNLOAD_ONLY YES
            PATCHES "${_create_dmg_patch}"
        )
        set(CREATE_DMG_PROGRAM "${create-dmg_SOURCE_DIR}/create-dmg")
    endif()

    install(CODE "set(CREATE_DMG_PROGRAM \"${CREATE_DMG_PROGRAM}\")")
    install(SCRIPT "${CMAKE_SOURCE_DIR}/cmake/install/CreateMacDMG.cmake")
endif()

# ============================================================================
# Native package — `qgc-package` target, selected via QGC_CPACK_GENERATOR.
# This is the production Windows installer. Linux retains the AppImage and
# macOS retains the DMG as separate default artifacts.
# Must follow all install() rules above: each CreateCPack*.cmake ends in
# include(CPack), which snapshots the install layout.
# ============================================================================
if(NOT QGC_BUILD_INSTALLER
   OR ANDROID
   OR IOS
)
    # Disable the effective generator without changing the cached selection, so
    # a later desktop configure can re-enable the user's chosen package type.
    set(QGC_CPACK_GENERATOR "")
elseif(WIN32 AND QGC_CPACK_GENERATOR STREQUAL "")
    # Windows has no separate installer wrapper; CPack NSIS is the production
    # installer. Keep this directory-scoped instead of changing the cache.
    set(QGC_CPACK_GENERATOR "NSIS")
endif()

if(LINUX)
    set(_qgc_platform_cpack_generators DEB RPM IFW TXZ)
elseif(WIN32)
    set(_qgc_platform_cpack_generators NSIS IFW TXZ)
elseif(MACOS)
    set(_qgc_platform_cpack_generators DragNDrop Bundle productbuild IFW TXZ)
else()
    set(_qgc_platform_cpack_generators "")
endif()

if(NOT QGC_CPACK_GENERATOR STREQUAL "" AND NOT QGC_CPACK_GENERATOR IN_LIST _qgc_platform_cpack_generators)
    message(FATAL_ERROR "QGC: QGC_CPACK_GENERATOR='${QGC_CPACK_GENERATOR}' is unavailable on ${CMAKE_SYSTEM_NAME}. " "Supported generators: ${_qgc_platform_cpack_generators}")
endif()

set(_qgc_cpack_module "")
if(QGC_CPACK_GENERATOR STREQUAL "DEB")
    set(_qgc_cpack_module "CPack/CreateCPackDeb.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "RPM")
    set(_qgc_cpack_module "CPack/CreateCPackRPM.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "NSIS")
    set(_qgc_cpack_module "CPack/CreateCPackNSIS.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "IFW")
    set(_qgc_cpack_module "CPack/CreateCPackIFW.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "DragNDrop")
    set(_qgc_cpack_module "CPack/CreateCPackDMG.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "Bundle")
    set(_qgc_cpack_module "CPack/CreateCPackBundle.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "productbuild")
    set(_qgc_cpack_module "CPack/CreateCPackProductBuild.cmake")
elseif(QGC_CPACK_GENERATOR STREQUAL "TXZ")
    set(_qgc_cpack_module "CPack/CreateCPackArchive.cmake")
elseif(NOT QGC_CPACK_GENERATOR STREQUAL "")
    message(FATAL_ERROR "QGC: unsupported QGC_CPACK_GENERATOR='${QGC_CPACK_GENERATOR}'. " "Choose DEB, RPM, NSIS, IFW, DragNDrop, Bundle, productbuild, TXZ, or empty.")
endif()

# Warn when the host can't actually build the selected Linux native package.
if(QGC_CPACK_GENERATOR STREQUAL "DEB"
   AND DEFINED QGC_LINUX_DISTRO_FAMILY
   AND NOT QGC_LINUX_DISTRO_FAMILY STREQUAL ""
   AND NOT QGC_LINUX_DISTRO_FAMILY STREQUAL "debian"
)
    message(WARNING "QGC: QGC_CPACK_GENERATOR=DEB on a non-Debian host (${QGC_LINUX_DISTRO}); " "cpack needs dpkg-dev/dpkg-shlibdeps to build the .deb.")
elseif(
    QGC_CPACK_GENERATOR STREQUAL "RPM"
    AND DEFINED QGC_LINUX_DISTRO_FAMILY
    AND NOT QGC_LINUX_DISTRO_FAMILY STREQUAL ""
    AND NOT QGC_LINUX_DISTRO_FAMILY STREQUAL "rhel"
)
    message(WARNING "QGC: QGC_CPACK_GENERATOR=RPM on a non-RPM host (${QGC_LINUX_DISTRO}); " "cpack needs rpmbuild to build the .rpm.")
endif()

if(_qgc_cpack_module)
    if(QGC_CPACK_GENERATOR STREQUAL "DEB" OR QGC_CPACK_GENERATOR STREQUAL "RPM")
        set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_BINARY_DIR}/qgc-package-release.cmake")
        qgc_configure_revision_file("${CMAKE_CURRENT_LIST_DIR}/CPack/PackageRelease.cmake.in" "${CPACK_PROJECT_CONFIG_FILE}" QGC_APP_VERSION_DEV QGC_GIT_HASH)
    endif()
    include("${CMAKE_SOURCE_DIR}/cmake/install/${_qgc_cpack_module}")
    add_custom_target(
        qgc-package
        COMMAND "${CMAKE_COMMAND}" "-DQGC_NATIVE_PACKAGE_VERSION=${PROJECT_VERSION}" -P "${CMAKE_SOURCE_DIR}/cmake/install/ValidatePackageVersion.cmake"
        COMMAND "${CMAKE_CPACK_COMMAND}" -G "${QGC_CPACK_GENERATOR}" -C "$<CONFIG>"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
        DEPENDS ${CMAKE_PROJECT_NAME}
        VERBATIM
        COMMENT "QGC: building ${QGC_CPACK_GENERATOR} package via CPack"
    )
elseif(
    QGC_BUILD_INSTALLER
    AND LINUX
    AND NOT ANDROID
    AND NOT IOS
    AND QGC_LINUX_DISTRO_FAMILY STREQUAL "arch"
)
    include("${CMAKE_SOURCE_DIR}/cmake/install/CreateArchPackage.cmake")
elseif(
    LINUX
    OR WIN32
    OR MACOS
)
    add_custom_target(
        qgc-package
        COMMAND "${CMAKE_COMMAND}" -E echo "QGC: QGC_CPACK_GENERATOR unset; no native package selected."
        VERBATIM
        COMMENT "QGC: no CPack generator selected"
    )
endif()
