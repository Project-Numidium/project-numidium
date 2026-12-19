numidium_add_executable(numidium_settings_access_benchmark access.cpp)
target_link_libraries(numidium_settings_access_benchmark benchmark::benchmark components)

target_compile_definitions(numidium_settings_access_benchmark
    PRIVATE NUMIDIUM_PROJECT_SOURCE_DIR=u8"${PROJECT_SOURCE_DIR}")

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium_settings_access_benchmark REUSE_FROM components)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium_settings_access_benchmark PRIVATE --coverage)
    target_link_libraries(numidium_settings_access_benchmark gcov)
endif()

if (WIN32)
    target_sources(numidium_settings_access_benchmark PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()
