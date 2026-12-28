# SPDX-License-Identifier: GPL-3.0-or-later
# Import only Collada. Other model formats must go through the engine's VFS readers.
function(numidium_add_assimp)
    include(FetchContent)
    # Assimp probes CMAKE_CXX_FLAGS before adding its own /source-charset.
    if(MSVC)
        string(APPEND CMAKE_CXX_FLAGS " /utf-8")
    endif()
    # osgAnimation exports STL template instantiations that collide with static Assimp on MSVC.
    if(WIN32)
        set(BUILD_SHARED_LIBS ON)
    else()
        set(BUILD_SHARED_LIBS OFF)
    endif()
    set(ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT OFF)
    set(ASSIMP_BUILD_COLLADA_IMPORTER ON)
    set(ASSIMP_NO_EXPORT ON)
    set(ASSIMP_BUILD_ASSIMP_TOOLS OFF)
    set(ASSIMP_BUILD_TESTS OFF)
    set(ASSIMP_BUILD_ZLIB OFF)
    set(ASSIMP_INSTALL OFF)
    set(ASSIMP_INSTALL_PDB OFF)
    set(ASSIMP_WARNINGS_AS_ERRORS OFF)
    set(ASSIMP_INJECT_DEBUG_POSTFIX OFF)
    set(ASSIMP_BUILD_DRACO OFF)
    set(ASSIMP_BUILD_SAMPLES OFF)
    FetchContent_Declare(numidium_assimp
        URL https://codeload.github.com/assimp/assimp/tar.gz/refs/tags/v6.0.6
        URL_HASH SHA512=58c34e74721feb4cd2951c317ec08653e574d1d9fd9551c2752f0733482b602e51b27da379d3ff3a596eba77a6366efb02e6d98cc3f244faa946b7634acaff60
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(numidium_assimp)
    configure_file("${numidium_assimp_SOURCE_DIR}/LICENSE" "${CMAKE_CURRENT_BINARY_DIR}/Assimp-LICENSE.txt" COPYONLY)
    set(NUMIDIUM_ASSIMP_NOTICE "${CMAKE_CURRENT_BINARY_DIR}/Assimp-LICENSE.txt" PARENT_SCOPE)
endfunction()
