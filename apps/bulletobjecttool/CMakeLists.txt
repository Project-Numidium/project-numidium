set(BULLETMESHTOOL
    main.cpp
)
source_group(apps\\bulletobjecttool FILES ${BULLETMESHTOOL})

numidium_add_executable(numidium-bulletobjecttool ${BULLETMESHTOOL})

target_link_libraries(numidium-bulletobjecttool
    Boost::program_options
    components
)

if (WIN32)
    target_sources(numidium-bulletobjecttool PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-bulletobjecttool PRIVATE --coverage)
    target_link_libraries(numidium-bulletobjecttool gcov)
endif()

if (NOT APPLE)
    install(TARGETS numidium-bulletobjecttool RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-bulletobjecttool REUSE_FROM components)
endif()
