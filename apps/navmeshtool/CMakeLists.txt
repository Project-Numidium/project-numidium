set(NAVMESHTOOL_LIB
    worldspacedata.cpp
    navmesh.cpp
)

source_group(apps\\navmeshtool FILES ${NAVMESHTOOL_LIB} main.cpp)

add_library(numidium-navmeshtool-lib STATIC ${NAVMESHTOOL_LIB})

if (ANDROID)
    add_library(numidium-navmeshtool SHARED main.cpp)
else()
    numidium_add_executable(numidium-navmeshtool main.cpp)
endif()

target_link_libraries(numidium-navmeshtool numidium-navmeshtool-lib)

target_link_libraries(numidium-navmeshtool-lib
    Boost::program_options
    components
)

if (WIN32)
    target_sources(numidium-navmeshtool PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-navmeshtool PRIVATE --coverage)
    target_link_libraries(numidium-navmeshtool gcov)
endif()

if (NOT APPLE)
    install(TARGETS numidium-navmeshtool RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-navmeshtool REUSE_FROM components)
endif()
