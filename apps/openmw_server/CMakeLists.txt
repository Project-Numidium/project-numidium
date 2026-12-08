add_library(openmw-server-content STATIC content.cpp content.hpp)
target_link_libraries(openmw-server-content PRIVATE components OpenSSL::Crypto)

openmw_add_executable(openmw-server main.cpp)
target_link_libraries(openmw-server PRIVATE openmw-server-content openmw-network)

if (BUILD_TESTING)
    openmw_add_executable(openmw-server-test testconnection.cpp)
    target_link_libraries(openmw-server-test PRIVATE components openmw-server-content openmw-network ${OPENMW_NETWORK_BACKEND})
    add_test(NAME openmw-server-connection COMMAND openmw-server-test)
    add_test(NAME openmw-server-world COMMAND openmw-server-test --world)
    set_tests_properties(openmw-server-connection openmw-server-world PROPERTIES TIMEOUT 30)
endif()
