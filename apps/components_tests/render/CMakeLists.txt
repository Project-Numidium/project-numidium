numidium_add_executable(numidium-render-test testrenderdata.cpp)
target_link_libraries(numidium-render-test PRIVATE components)
add_test(NAME numidium-render-data COMMAND numidium-render-test)
add_test(NAME numidium-bundled-markers COMMAND numidium-render-test "${CMAKE_SOURCE_DIR}/files/opencs/selectionmarker.nif")
