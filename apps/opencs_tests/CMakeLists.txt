file(GLOB OPENCS_TESTS_SRC_FILES
    main.cpp
    model/world/testinfocollection.cpp
    model/world/testscripttext.cpp
    model/world/testrefidcollection.cpp
    model/world/testuniversalid.cpp
)

source_group(apps\\numidium-cs-tests FILES ${OPENCS_TESTS_SRC_FILES})

numidium_add_executable(numidium-cs-tests ${OPENCS_TESTS_SRC_FILES})

target_include_directories(numidium-cs-tests SYSTEM PRIVATE ${GTEST_INCLUDE_DIRS})
target_include_directories(numidium-cs-tests SYSTEM PRIVATE ${GMOCK_INCLUDE_DIRS})

target_link_libraries(numidium-cs-tests PRIVATE
    numidium-cs-lib
    GTest::GTest
    GMock::GMock
)

if (WIN32)
    target_sources(numidium-cs-tests PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-cs-tests PRIVATE --coverage)
    target_link_libraries(numidium-cs-tests PRIVATE gcov)
endif()

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-cs-tests REUSE_FROM components)
endif()
