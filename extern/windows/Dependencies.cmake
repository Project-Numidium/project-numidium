# SPDX-License-Identifier: GPL-3.0-or-later
# Loaded before project() by the Visual Studio preset so the toolchain is ready
# before CMake tests the compiler. Only download packages missing from deps.
include_guard(GLOBAL)
set(deps "${CMAKE_SOURCE_DIR}/deps")
file(MAKE_DIRECTORY "${deps}")

function(install_client_toolchain)
    set(bundle "vcpkg-x64-windows-2022-2026-11-05")
    set(toolchain "${deps}/${bundle}/scripts/buildsystems/vcpkg.cmake")
    if(NOT EXISTS "${toolchain}")
        message(STATUS "Fetching the Windows client SDK")
        file(DOWNLOAD
            "https://github.com/OpenMW/openmw-deps-build/releases/download/2026-11-05/${bundle}.7z"
            "${deps}/${bundle}.7z"
            EXPECTED_HASH SHA512=3764d7aa7b74365199fcc2c1716413d7bf88533cf9abc38a274873d85b6ccde01a82c15ee48fc46eb0138f7077e7a02bbe5d356301a10d4052b42f03b9d2c82a
            SHOW_PROGRESS)
        file(ARCHIVE_EXTRACT INPUT "${deps}/${bundle}.7z" DESTINATION "${deps}/${bundle}")
    endif()
    set(CMAKE_TOOLCHAIN_FILE "${toolchain}" CACHE FILEPATH "Windows client toolchain")
endfunction()

function(install_qt_sdk)
    set(qt "${deps}/Qt/6.6.3/msvc2019_64")
    if(NOT EXISTS "${qt}/lib/cmake/Qt6/Qt6Config.cmake")
        message(STATUS "Installing Qt 6.6.3")
        set(aqt "${deps}/aqt_x64-v3.1.15.exe")
        file(DOWNLOAD "https://github.com/miurahr/aqtinstall/releases/download/v3.1.15/aqt_x64.exe" "${aqt}"
            EXPECTED_HASH SHA256=f9e9acc05975f2e70e4935ace76b41882cda4b53eb779c9bcf1d87a95029a6b0)
        file(MAKE_DIRECTORY "${deps}/Qt")
        execute_process(COMMAND "${aqt}" install-qt windows desktop 6.6.3 win64_msvc2019_64
            WORKING_DIRECTORY "${deps}/Qt" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    list(PREPEND CMAKE_PREFIX_PATH "${qt}")
    set(CMAKE_PREFIX_PATH "${CMAKE_PREFIX_PATH}" PARENT_SCOPE)
endfunction()

# The transport uses static libraries with the dynamic MSVC runtime. Keep its
# OpenSSL and Protobuf separate from the client's shared packages.
function(install_network_sdk)
    set(root "${deps}/network-vcpkg")
    # Visual Studio generates both /MDd and /MD configurations in one solution.
    set(triplet "x64-windows-static-md")
    set(prefix "${root}/installed/${triplet}")
    if(NOT EXISTS "${prefix}/share/gamenetworkingsockets/GameNetworkingSocketsConfig.cmake")
        message(STATUS "Installing GameNetworkingSockets")
        if(NOT EXISTS "${root}/.vcpkg-root")
            find_package(Git REQUIRED)
            execute_process(COMMAND "${GIT_EXECUTABLE}" init "${root}" COMMAND_ERROR_IS_FATAL ANY)
            execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${root}" fetch --depth 1
                https://github.com/microsoft/vcpkg.git 13e97b5495758e7e98b080b21bfd6a549c76a8e3
                COMMAND_ERROR_IS_FATAL ANY)
            execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${root}" checkout --detach FETCH_HEAD
                COMMAND_ERROR_IS_FATAL ANY)
        endif()
        if(NOT EXISTS "${root}/vcpkg.exe")
            execute_process(COMMAND "${root}/bootstrap-vcpkg.bat" -disableMetrics
                WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
        endif()
        execute_process(COMMAND "${root}/vcpkg.exe" install "gamenetworkingsockets[core]:${triplet}"
            "--overlay-ports=${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ports"
            WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    # Existing solutions cache the old SDK's package and library paths. A new
    # package root alone does not invalidate find_package or find_library.
    set(old_prefix "${root}/installed/x64-windows-static-md-release")
    foreach(entry IN ITEMS GameNetworkingSockets_ROOT GameNetworkingSockets_DIR Protobuf_DIR Protobuf_PROTOC_EXECUTABLE
            absl_DIR utf8_range_DIR OpenSSL_DIR OPENSSL_INCLUDE_DIR
            LIB_EAY_DEBUG LIB_EAY_RELEASE SSL_EAY_DEBUG SSL_EAY_RELEASE)
        cmake_path(IS_PREFIX old_prefix "${${entry}}" NORMALIZE from_old_sdk)
        if(from_old_sdk)
            unset(${entry} CACHE)
        endif()
    endforeach()

    # The client toolchain doesn't run the network prefix's vcpkg wrappers.
    # Locate the host compiler and the identically named Debug OpenSSL libraries.
    find_program(Protobuf_PROTOC_EXECUTABLE protoc.exe PATHS "${prefix}/tools/protobuf" NO_DEFAULT_PATH REQUIRED)
    find_file(LIB_EAY_DEBUG libcrypto.lib PATHS "${prefix}/debug/lib" NO_DEFAULT_PATH REQUIRED)
    find_file(SSL_EAY_DEBUG libssl.lib PATHS "${prefix}/debug/lib" NO_DEFAULT_PATH REQUIRED)
    set(GameNetworkingSockets_ROOT "${prefix}" PARENT_SCOPE)
endfunction()

# Reuse the pinned vcpkg checkout without mixing dynamic Vulkan packages
# with the static network triplet or replacing the system Vulkan loader.
function(install_vulkan_sdk)
    set(root "${CMAKE_SOURCE_DIR}/deps/network-vcpkg")
    set(installed "${CMAKE_SOURCE_DIR}/deps/vulkan-vcpkg/installed")
    set(prefix "${installed}/x64-windows")
    if(NOT EXISTS "${prefix}/include/vulkan/vulkan.h" OR NOT EXISTS "${prefix}/lib/vulkan-1.lib"
            OR NOT EXISTS "${prefix}/tools/glslang/glslangValidator.exe")
        message(STATUS "Installing Vulkan development files")
        execute_process(COMMAND "${root}/vcpkg.exe" install "vulkan-loader[core]:x64-windows"
            "glslang[tools]:x64-windows" "--x-install-root=${installed}" WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
    endif()
    set(Vulkan_INCLUDE_DIR "${prefix}/include" PARENT_SCOPE)
    set(Vulkan_LIBRARY "${prefix}/lib/vulkan-1.lib" PARENT_SCOPE)
endfunction()

install_client_toolchain()
install_qt_sdk()
install_network_sdk()

# Use local source mirrors when present. Otherwise FetchContent retrieves
# the pinned sources as usual and the build tree can still be discarded.
foreach(source IN ITEMS luau utfcpp pugixml extern/glm extern/mygui extern/recastnavigation extern/sqlite3 extern/yaml-cpp)
    if(IS_DIRECTORY "${deps}/sources/${source}")
        get_filename_component(dependency "${source}" NAME)
        string(TOUPPER "${dependency}" dependency)
        set(FETCHCONTENT_SOURCE_DIR_${dependency} "${deps}/sources/${source}" CACHE PATH "Local source for ${dependency}")
    endif()
endforeach()
