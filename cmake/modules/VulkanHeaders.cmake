include_guard(GLOBAL)

# Vulkan headers, which Qt needs on Windows when no Vulkan SDK is installed.
if(TARGET Vulkan::Headers)
    return()
endif()

find_package(Vulkan QUIET COMPONENTS Headers)
if(NOT Vulkan_FOUND)
    CPMAddPackage(
        NAME VulkanHeaders
        GITHUB_REPOSITORY KhronosGroup/Vulkan-Headers
        GIT_TAG vulkan-sdk-1.4.341.0
        SYSTEM YES
    )
    if(VulkanHeaders_SOURCE_DIR)
        # FindVulkan owns this mixed-case cache variable.
        # cmake-lint: disable=C0103
        set(Vulkan_INCLUDE_DIR
            "${VulkanHeaders_SOURCE_DIR}/include"
            CACHE PATH "" FORCE
        )
    endif()
endif()
