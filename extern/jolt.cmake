# Keep upstream options local to Jolt. The game and normal tests continue using Bullet.
function(numidium_add_jolt)
    include(FetchContent)
    set(revision 0373ec0dd762e4bc2f6acdb08371ee84fa23c6db) # v5.3.0
    set(archive "${CMAKE_SOURCE_DIR}/deps/sources/JoltPhysics-${revision}.zip")
    if(NOT EXISTS "${archive}")
        set(archive "https://codeload.github.com/jrouwe/JoltPhysics/zip/${revision}")
    endif()
    FetchContent_Declare(numidium_jolt
        URL "${archive}"
        URL_HASH SHA256=ec430bd1d69ea5c81c1d62cf391a4c4d31bdad839aac9c64ea12b3c3782ec75c
        SOURCE_SUBDIR Build
    )
    set(DOUBLE_PRECISION ON)
    set(BUILD_SHARED_LIBS OFF)
    set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF)
    set(OVERRIDE_CXX_FLAGS OFF)
    set(INTERPROCEDURAL_OPTIMIZATION OFF)
    set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF)
    set(CPP_RTTI_ENABLED ON)
    set(CPP_EXCEPTIONS_ENABLED ON)
    set(ENABLE_ALL_WARNINGS OFF)
    set(ENABLE_INSTALL OFF)
    foreach(feature SSE4_1 SSE4_2 AVX AVX2 AVX512 LZCNT TZCNT F16C FMADD)
        set(USE_${feature} OFF)
    endforeach()
    FetchContent_MakeAvailable(numidium_jolt)
endfunction()
