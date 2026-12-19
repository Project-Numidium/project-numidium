numidium_add_executable(numidium-luav2-test testruntime.cpp)
target_link_libraries(numidium-luav2-test PRIVATE components)
add_test(NAME numidium-luav2-runtime COMMAND numidium-luav2-test)
add_test(NAME numidium-luav2-tooltips COMMAND numidium-luav2-test
    --tooltips "${PROJECT_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind" "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME numidium-luav2-controls COMMAND numidium-luav2-test
    --controls "${PROJECT_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind" "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(numidium-luav2-runtime PROPERTIES TIMEOUT 20)
