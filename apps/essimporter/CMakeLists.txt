numidium_add_executable(numidium-essimporter main.cpp importer.cpp)

target_link_libraries(numidium-essimporter
    Boost::program_options
    components
)

if (WIN32)
    target_sources(numidium-essimporter PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-essimporter PRIVATE --coverage)
    target_link_libraries(numidium-essimporter gcov)
endif()

if (NOT APPLE)
    install(TARGETS numidium-essimporter RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-essimporter PRIVATE
        <algorithm>
        <filesystem>
        <fstream>
        <string>
        <vector>
    )
endif()
