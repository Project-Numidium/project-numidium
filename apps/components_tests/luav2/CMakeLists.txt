openmw_add_executable(openmw-luav2-test testruntime.cpp)
target_link_libraries(openmw-luav2-test PRIVATE components)
add_test(NAME openmw-luav2-runtime COMMAND openmw-luav2-test)
add_test(NAME openmw-luav2-controls COMMAND openmw-luav2-test
    --controls "${PROJECT_SOURCE_DIR}/files/data/scripts/omw-v2/morrowind" "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(openmw-luav2-runtime PROPERTIES TIMEOUT 20)
