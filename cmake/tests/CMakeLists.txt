include("${CMAKE_CURRENT_SOURCE_DIR}/ExpectedFailureTest.cmake")

set(_qgc_cmake_fixture_source "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/ModuleContracts")
set(_qgc_cmake_fixture_root "${CMAKE_CURRENT_BINARY_DIR}/ModuleContracts")

# Registers a test that configures the ModuleContracts fixture for test_case and expects success.
function(qgc_add_cmake_contract_test test_name test_case)
    add_test(
        NAME "CMake.${test_name}" COMMAND "${CMAKE_COMMAND}" --fresh -S "${_qgc_cmake_fixture_source}" -B "${_qgc_cmake_fixture_root}/${test_name}"
                                          "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DTEST_CASE=${test_case}"
    )
    set_tests_properties("CMake.${test_name}" PROPERTIES LABELS "CMake;Unit")
endfunction()

qgc_add_cmake_contract_test(CompilerWarningsWerrorOn compiler-warnings-on)
qgc_add_cmake_contract_test(CompilerWarningsWerrorOff compiler-warnings-off)
qgc_add_cmake_contract_test(CompilerWarningsProjectTargets compiler-warnings-project-targets)
qgc_add_cmake_contract_test(UnityProjectTargets unity-project-targets)
qgc_add_cmake_contract_test(QmlCacheGroups qml-cache-groups)
qgc_add_cmake_contract_test(AutogenProjectTargetsStandard autogen-project-targets-standard)
qgc_add_cmake_contract_test(AutogenProjectTargetsCustom autogen-project-targets-custom)
qgc_add_cmake_contract_test(CoverageClean coverage-clean)
qgc_add_cmake_contract_test(HelpersCpmAdded helpers-cpm-added)
qgc_add_cmake_contract_test(HelpersBigResources helpers-big-resources)
qgc_add_cmake_contract_test(HelpersCcachePch helpers-ccache-pch)
qgc_add_cmake_contract_test(HelpersSccachePch helpers-sccache-pch)
qgc_add_cmake_contract_test(HelpersCacheProgramLookup helpers-cache-program-lookup)
qgc_add_cmake_contract_test(HelpersCachingOff helpers-caching-off)
qgc_add_cmake_contract_test(HelpersClangTidyOff helpers-clang-tidy-off)
qgc_add_cmake_contract_test(HelpersCompileCommandsLink helpers-compile-commands-link)
qgc_add_cmake_contract_test(HelpersLinkReport helpers-link-report)
qgc_add_cmake_contract_test(HelpersLtoCache helpers-lto-cache)
qgc_add_cmake_contract_test(HelpersMemcheckOptions helpers-memcheck-options)
qgc_add_cmake_contract_test(HelpersMsvcLinker helpers-msvc-linker)
qgc_add_cmake_contract_test(HelpersMsvcRuntime helpers-msvc-runtime)
qgc_add_cmake_contract_test(HelpersMoccacheTargets helpers-moccache-targets)
qgc_add_cmake_contract_test(HelpersQmlcachegenLauncher helpers-qmlcachegen-launcher)
qgc_add_cmake_contract_test(HelpersRccLauncher helpers-rcc-launcher)
qgc_add_cmake_contract_test(HelpersWriteIfChanged helpers-write-if-changed)
qgc_add_cmake_contract_test(PythonVenvStaleCache python-venv-stale-cache)
qgc_add_cmake_contract_test(PythonVenvFetchUv python-venv-fetch-uv)
qgc_add_cmake_contract_test(QmlCodegenValid qml-codegen-valid)
qgc_add_cmake_contract_test(QmlCodegenConfigureValid qml-codegen-configure-valid)
qgc_add_cmake_contract_test(QmlCodegenConfigureListOutputs qml-codegen-configure-list-outputs)
qgc_add_cmake_contract_test(QGCTestTimeoutZero qgc-test-timeout-zero)
qgc_add_cmake_contract_test(QGCTestTimeoutOrder qgc-test-timeout-order)
qgc_add_cmake_contract_test(QGCTestShards qgc-test-shards)
qgc_add_cmake_contract_test(QGCTestProcessors qgc-test-processors)
qgc_add_cmake_contract_test(QGCTestCosts qgc-test-costs)
qgc_add_cmake_contract_test(QGCTestSuites qgc-test-suites)
qgc_add_cmake_contract_test(QGCTestBatches qgc-test-batches)
qgc_add_cmake_contract_test(LibArchiveDecodersPresent libarchive-decoders-present)
qgc_add_cmake_contract_test(LibArchiveDecodersUnbuildable libarchive-decoders-unbuildable)
qgc_add_cmake_contract_test(LibArchiveDecodersMixed libarchive-decoders-mixed)
# A check that cannot be built warns, and lets the configure go on
set_tests_properties(CMake.LibArchiveDecodersPresent CMake.LibArchiveDecodersMixed PROPERTIES FAIL_REGULAR_EXPRESSION "cannot check that")
set_tests_properties(CMake.LibArchiveDecodersUnbuildable PROPERTIES PASS_REGULAR_EXPRESSION "cannot check that")

qgc_add_cmake_contract_test(PrintSummaryIpo print-summary-ipo)
set_tests_properties(CMake.PrintSummaryIpo PROPERTIES PASS_REGULAR_EXPRESSION "IPO/LTO: +ON \\(Release\\)")

# Coverage and sanitizers need GCC or Clang
if(NOT MSVC)
    qgc_add_cmake_contract_test(CoverageProjectTargets coverage-project-targets)
    qgc_add_cmake_contract_test(CoverageCleanWithoutGcovr coverage-clean-without-gcovr)
    qgc_add_cmake_contract_test(SanitizerProjectTargets sanitizer-project-targets)
endif()

qgc_add_expected_failure_test(
    NAME CMake.CustomDirEscape
    EXPECTED_REGEX "QGC_CUSTOM_DIR must be a non-empty path"
    LABELS CMake Unit
    ARGS "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DBINARY_DIR=${_qgc_cmake_fixture_root}/custom-dir-escape" "-DCONFIGURE_ARGUMENT=-DQGC_CUSTOM_DIR=../outside"
)

if(NOT CMAKE_HOST_WIN32)
    add_test(NAME CMake.ApplePkgConfig COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_apple_pkg_config.cmake")
    set_tests_properties(
        CMake.ApplePkgConfig
        PROPERTIES
            LABELS "CMake;Unit"
            FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
    )
    add_test(NAME CMake.HostEnvironment COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_host_environment.cmake")
    set_tests_properties(
        CMake.HostEnvironment
        PROPERTIES
            LABELS "CMake;Unit"
            FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
    )
    add_test(NAME CMake.DeferInstallNames COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_defer_install_names.cmake")
    set_tests_properties(
        CMake.DeferInstallNames
        PROPERTIES
            LABELS "CMake;Unit"
            FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
    )
endif()
add_test(NAME CMake.DownloadHelper COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_download_helper.cmake")
set_tests_properties(
    CMake.DownloadHelper
    PROPERTIES
        LABELS "CMake;Unit"
        FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
)

add_test(NAME CMake.BundledDecoderExports COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_bundled_decoder_exports.cmake")
set_tests_properties(
    CMake.BundledDecoderExports
    PROPERTIES
        LABELS "CMake;Unit"
        FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
)

add_test(NAME CMake.GitSparseCheckout COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_git_sparse_checkout.cmake")
set_tests_properties(
    CMake.GitSparseCheckout
    PROPERTIES
        LABELS "CMake;Unit"
        FAIL_REGULAR_EXPRESSION "ASSERT|FATAL_ERROR|CMake Error"
        SKIP_REGULAR_EXPRESSION "QGC_TEST_SKIPPED"
)

set(_qgc_expected_failure_cases
    "QmlCodegenMissingNames|qml-codegen-missing-names|QML_NAMES is required"
    "QmlCodegenListOutputsWithNames|qml-codegen-list-outputs-with-names|LIST_OUTPUTS are mutually exclusive"
    "QmlCodegenMissingPython|qml-codegen-missing-python|Python3::Interpreter target is required"
    "QmlCodegenUnknownArgument|qml-codegen-unknown-argument|unknown arguments"
    "QmlCodegenDuplicateOutput|qml-codegen-duplicate-output|contains duplicate outputs"
    "QmlCodegenEscapedOutput|qml-codegen-escaped-output|must stay under OUTPUT_DIR"
    "QmlCodegenOutputOutsideBuild|qml-codegen-output-outside-build|OUTPUT_DIR must stay under CMAKE_BINARY_DIR"
    "QmlCodegenConfigureMissingOutput|qml-codegen-configure-missing-output|did not produce declared output"
    "QmlCodegenBuildDependsOverlap|qml-codegen-build-depends-overlap|BUILD_DEPENDS entry is also in DEPENDS"
    "QGCTestUnknownArgument|qgc-test-unknown-argument|unknown arguments"
    "QGCTestMissingTimeout|qgc-test-missing-timeout|missing values for"
    "QGCTestUnsafeName|qgc-test-unsafe-name|test name contains unsafe characters"
    "QGCTestInvalidShards|qgc-test-invalid-shards|SHARDS must be an integer greater than 1"
    "QGCTestSuitesWithoutLabels|qgc-test-suites-without-labels|expected suites followed by LABELS"
    "QGCTestInvalidParallelLevel|qgc-test-invalid-parallel-level|QGC_TEST_PARALLEL_LEVEL must be a positive integer"
    "QGCTestInvalidBatchSize|qgc-test-invalid-batch-size|QGC_TEST_BATCH_SIZE must be a positive integer"
    "CoverageInvalidThreshold|coverage-invalid-threshold|must be an integer from 0 through 100"
    "DownloadTimeoutZero|download-timeout-zero|TIMEOUT must be a positive integer"
    "HelpersCpmMissing|helpers-cpm-missing|required dependency"
    "HelpersCpmInvalidName|helpers-cpm-invalid-name|exactly one valid CPM package name is required"
    "HelpersJsonUnknownArgument|helpers-json-unknown-argument|unknown arguments"
    "HelpersJsonEscapedPattern|helpers-json-escaped-pattern|PATTERN must remain under the current source directory"
    "HelpersLicenseMissingFile|helpers-license-missing-file|missing/LICENSE does not exist"
    "PythonVenvMissingUv|python-venv-missing-uv|uv was not found"
    "LibArchiveDecodersMissing|libarchive-decoders-missing|built without zlib or liblzma"
)
if(NOT MSVC)
    list(APPEND _qgc_expected_failure_cases "CoverageReleaseRequest|coverage-release-request|Code coverage requires a Debug build"
         "SanitizerReleaseRequest|sanitizer-release-request|Sanitizers require Debug or RelWithDebInfo builds"
    )
endif()
# <test name>|<ModuleContracts TEST_CASE>|<expected diagnostic>
foreach(qgc_failure_case IN LISTS _qgc_expected_failure_cases)
    string(REPLACE "|" ";" _qgc_failure_parts "${qgc_failure_case}")
    list(GET _qgc_failure_parts 0 _qgc_test_name)
    list(GET _qgc_failure_parts 1 _qgc_test_case)
    list(GET _qgc_failure_parts 2 _qgc_expected_regex)
    qgc_add_expected_failure_test(
        NAME "CMake.${_qgc_test_name}"
        EXPECTED_REGEX "${_qgc_expected_regex}"
        LABELS CMake Unit
        ARGS "-DSOURCE_DIR=${_qgc_cmake_fixture_source}" "-DBINARY_DIR=${_qgc_cmake_fixture_root}/${_qgc_test_name}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake"
             "-DTEST_CASE=${_qgc_test_case}"
    )
endforeach()

if(CMAKE_GENERATOR MATCHES "^Ninja" AND NOT CMAKE_CROSSCOMPILING)
    add_test(
        NAME CMake.QGCTestIncrementalMoc
        COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/IncrementalMoc" "-DQt6_DIR=${Qt6_DIR}"
                "-DNINJA=${CMAKE_MAKE_PROGRAM}" "-DCOMPILER=${CMAKE_CXX_COMPILER}" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_test_moc.cmake"
    )
    set_tests_properties(CMake.QGCTestIncrementalMoc PROPERTIES LABELS "CMake;Unit")
endif()

if(CMAKE_GENERATOR STREQUAL "Ninja" AND NOT CMAKE_CROSSCOMPILING)
    add_test(
        NAME CMake.IncrementalBuild
        COMMAND
            "${CMAKE_COMMAND}" "-DQGC_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/IncrementalBuild"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/IncrementalBuild" "-DPYTHON=${Python3_EXECUTABLE}" "-DQt6_DIR=${Qt6_DIR}" -P
            "${CMAKE_CURRENT_SOURCE_DIR}/run_incremental_build_test.cmake"
    )
    set_tests_properties(CMake.IncrementalBuild PROPERTIES LABELS "CMake;Unit")
endif()

add_test(
    NAME CMake.HelpersInstallLicense
    COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${_qgc_cmake_fixture_source}"
            "-DFIXTURE_BINARY_DIR=${_qgc_cmake_fixture_root}/HelpersInstallLicense" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_install_license_test.cmake"
)
set_tests_properties(CMake.HelpersInstallLicense PROPERTIES LABELS "CMake;Unit")

add_test(
    NAME CMake.QGCTestMultiConfig
    COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/MultiConfigCTest"
            "-DFIXTURE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/MultiConfigCTest" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_multi_config_test.cmake"
)
set_tests_properties(CMake.QGCTestMultiConfig PROPERTIES LABELS "CMake;Unit")

add_test(
    NAME CMake.CheckResultCache
    COMMAND
        "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DGENERATOR=${CMAKE_GENERATOR}"
        "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/CheckResultCache" "-DFIXTURE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/CheckResultCache" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/run_check_result_cache_test.cmake"
)
set_tests_properties(CMake.CheckResultCache PROPERTIES LABELS "CMake;Unit")

add_test(
    NAME CMake.MoccacheLauncherStable
    COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/MoccacheLauncher"
            "-DFIXTURE_BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/MoccacheLauncher" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_moccache_launcher_test.cmake"
)
set_tests_properties(
    CMake.MoccacheLauncherStable
    PROPERTIES
        LABELS "CMake;Unit"
        SKIP_REGULAR_EXPRESSION "QGC_TEST_SKIPPED"
)

add_test(
    NAME CMake.GitConfigureDepends
    COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/GitConfigureDepends"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/GitConfigureDepends" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_git_configure_depends_test.cmake"
)
set_tests_properties(
    CMake.GitConfigureDepends
    PROPERTIES
        LABELS "CMake;Unit"
        SKIP_REGULAR_EXPRESSION "QGC_TEST_SKIPPED"
)

add_test(
    NAME CMake.CacheDefault COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/CacheDefault"
                                    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/CacheDefault" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_cache_default_test.cmake"
)
set_tests_properties(CMake.CacheDefault PROPERTIES LABELS "CMake;Unit")

add_test(
    NAME CMake.InstalledHeaders
    COMMAND "${CMAKE_COMMAND}" "-DQGC_MODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/InstalledHeaders"
            "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/InstalledHeaders" -P "${CMAKE_CURRENT_SOURCE_DIR}/run_installed_headers_test.cmake"
)
set_tests_properties(CMake.InstalledHeaders PROPERTIES LABELS "CMake;Unit")

# MAVLink's CMake project, XML and generator come from the source this build uses.
add_test(
    NAME CMake.MAVLinkInputs
    COMMAND
        "${CMAKE_COMMAND}" "-DQGC_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DMAVLINK_SOURCE_DIR=${mavlink_SOURCE_DIR}" "-DPYTHON=${Python3_EXECUTABLE}"
        "-DFIXTURE_SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/MAVLinkInputs" "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/MAVLinkInputs" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/run_mavlink_inputs_test.cmake"
)
set_tests_properties(CMake.MAVLinkInputs PROPERTIES LABELS "CMake;Unit")

# Fixtures use the generator and compilers of this build, not the ones CMake would pick for the host
cmake_path(GET CMAKE_MAKE_PROGRAM PARENT_PATH _qgc_make_program_dir)
get_property(
    _qgc_cmake_tests
    DIRECTORY
    PROPERTY TESTS
)
set_tests_properties(
    ${_qgc_cmake_tests}
    PROPERTIES
        ENVIRONMENT "CMAKE_GENERATOR=${CMAKE_GENERATOR};CC=${CMAKE_C_COMPILER};CXX=${CMAKE_CXX_COMPILER}"
        ENVIRONMENT_MODIFICATION "PATH=path_list_append:${_qgc_make_program_dir}"
)
