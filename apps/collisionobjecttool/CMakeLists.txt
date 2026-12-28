set(COLLISIONMESHTOOL
    main.cpp
)
source_group(apps\\collisionobjecttool FILES ${COLLISIONMESHTOOL})

numidium_add_executable(numidium-collisionobjecttool ${COLLISIONMESHTOOL})
numidium_headless_target(numidium-collisionobjecttool)

target_link_libraries(numidium-collisionobjecttool
    Boost::program_options
    components
)

if (WIN32)
    target_sources(numidium-collisionobjecttool PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-collisionobjecttool PRIVATE --coverage)
    target_link_libraries(numidium-collisionobjecttool gcov)
endif()

if (NOT APPLE)
    install(TARGETS numidium-collisionobjecttool RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()
