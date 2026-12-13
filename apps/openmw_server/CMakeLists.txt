openmw_add_executable(openmw-server main.cpp)
target_link_libraries(openmw-server PRIVATE openmw-network)

if (BUILD_TESTING)
    openmw_add_executable(openmw-persistence-test testpersistence.cpp)
    target_link_libraries(openmw-persistence-test PRIVATE components)
    add_test(NAME openmw-server-persistence COMMAND openmw-persistence-test)

    openmw_add_executable(openmw-server-test testconnection.cpp testscripting.cpp)
    target_link_libraries(openmw-server-test PRIVATE components openmw-network)
    add_test(NAME openmw-server-connection COMMAND openmw-server-test)
    add_test(NAME openmw-server-world COMMAND openmw-server-test --world)
    set_tests_properties(openmw-server-connection openmw-server-world PROPERTIES TIMEOUT 30)
endif()
