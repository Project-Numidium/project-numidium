numidium_add_executable(numidium_detournavigator_navmeshtilescache_benchmark navmeshtilescache.cpp)
target_link_libraries(numidium_detournavigator_navmeshtilescache_benchmark benchmark::benchmark components)

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium_detournavigator_navmeshtilescache_benchmark REUSE_FROM components)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium_detournavigator_navmeshtilescache_benchmark PRIVATE --coverage)
    target_link_libraries(numidium_detournavigator_navmeshtilescache_benchmark gcov)
endif()

if (WIN32)
    target_sources(numidium_detournavigator_navmeshtilescache_benchmark PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()
