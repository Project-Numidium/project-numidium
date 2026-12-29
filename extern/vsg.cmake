# SPDX-License-Identifier: GPL-3.0-or-later
function(numidium_add_vsg)
    # Normal builds use FindVulkan (including VULKAN_SDK). The Windows preset
    # also supplies a local SDK recipe for machines with just the GPU driver.
    if(COMMAND install_vulkan_sdk)
        find_package(Vulkan 1.1.70 QUIET)
        if(NOT Vulkan_FOUND OR NOT Vulkan_GLSLANG_VALIDATOR_EXECUTABLE)
            install_vulkan_sdk()
        endif()
    endif()
    find_package(Vulkan 1.1.70 REQUIRED)

    find_program(NUMIDIUM_GLSLANG NAMES glslangValidator glslang
        HINTS "$ENV{VULKAN_SDK}/bin" "${CMAKE_SOURCE_DIR}/deps/vulkan-vcpkg/installed/x64-windows/tools/glslang"
        REQUIRED)

    include(FetchContent)
    set(version 1.1.15)
    set(archive "${CMAKE_SOURCE_DIR}/deps/sources/VulkanSceneGraph-${version}.tar.gz")
    if(NOT EXISTS "${archive}")
        set(archive "https://codeload.github.com/vsg-dev/VulkanSceneGraph/tar.gz/v${version}")
    endif()
    FetchContent_Declare(numidium_vsg
        URL "${archive}"
        URL_HASH SHA256=a272709905b688eb306f84931479e29e173d35a394744f656d0fba366a811ced
        SYSTEM EXCLUDE_FROM_ALL
    )

    # SDL owns the native window. The client uses glslang directly for NFX.
    # Built-in VSG shaders remain precompiled.
    # Keep upstream developer targets (including git clean) out of the parent build.
    set(CMAKE_DISABLE_FIND_PACKAGE_Git ON)
    set(Git_FOUND FALSE)
    set(CMAKE_DISABLE_FIND_PACKAGE_Doxygen ON)
    set(DOXYGEN_FOUND FALSE)
    if(NOT CMAKE_BUILD_TYPE)
        # Prevent vsgMacros from forcing a build type into the parent cache.
        set(CMAKE_BUILD_TYPE Release)
    endif()
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(VSG_SUPPORTS_Windowing OFF)
    set(VSG_SUPPORTS_ShaderCompiler OFF)
    # vsgMacros sets project-wide cache defaults for output name suffixes.
    # Keep them from renaming Numidium and unrelated libraries on reconfigure.
    foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        if(NOT DEFINED CACHE{CMAKE_${config}_POSTFIX})
            list(APPEND new_postfixes CMAKE_${config}_POSTFIX)
        endif()
    endforeach()
    FetchContent_MakeAvailable(numidium_vsg)
    foreach(entry IN LISTS new_postfixes)
        unset(${entry} CACHE)
    endforeach()

    file(READ "${numidium_vsg_SOURCE_DIR}/LICENSE.md" license)
    file(READ "${numidium_vsg_SOURCE_DIR}/LICENSE.Vulkan-Headers.md" headers_license)
    set(compiler_notice "${CMAKE_SOURCE_DIR}/deps/vulkan-vcpkg/installed/x64-windows/share/glslang/copyright")
    if(EXISTS "${compiler_notice}")
        file(READ "${compiler_notice}" glslang_license)
    endif()
    file(GENERATE OUTPUT "${Numidium_BINARY_DIR}/VSG-Licenses.txt" CONTENT "${license}\n${headers_license}\n${glslang_license}")
    set(NUMIDIUM_VSG_NOTICES "${Numidium_BINARY_DIR}/VSG-Licenses.txt" PARENT_SCOPE)
endfunction()
