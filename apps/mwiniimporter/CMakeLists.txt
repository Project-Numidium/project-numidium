set(MWINIIMPORT
    main.cpp
    importer.cpp
)

set(MWINIIMPORT_HEADER
    importer.hpp
)

source_group(launcher FILES ${MWINIIMPORT} ${MWINIIMPORT_HEADER})

numidium_add_executable(numidium-iniimporter
    ${MWINIIMPORT}
)

target_link_libraries(numidium-iniimporter
    Boost::program_options
    components
)

if (WIN32)
    target_sources(numidium-iniimporter PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (NOT APPLE)
    install(TARGETS numidium-iniimporter RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()

if (MINGW)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -municode")
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-iniimporter PRIVATE --coverage)
    target_link_libraries(numidium-iniimporter gcov)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-iniimporter REUSE_FROM components)
endif()
