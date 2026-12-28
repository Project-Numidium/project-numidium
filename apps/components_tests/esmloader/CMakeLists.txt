numidium_add_executable(numidium-esmloader-test testinteriors.cpp)
target_link_libraries(numidium-esmloader-test PRIVATE components numidium-network)
numidium_headless_target(numidium-esmloader-test)
add_test(NAME numidium-interiors COMMAND numidium-esmloader-test)
