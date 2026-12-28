# The desktop client embeds its SPIR-V. Only the editor and its asset tests
# consume the compatibility shader directory.
if (BUILD_OPENCS OR BUILD_OPENCS_TESTS OR BUILD_COMPONENTS_TESTS)
    add_subdirectory(shaders)
endif()
add_subdirectory(data)
add_subdirectory(data-mw)
add_subdirectory(lua_api)

if (NOT DEFINED NUMIDIUM_RESOURCES_ROOT)
    return()
endif()

copy_resource_file("launcher/images/numidium.png" "${NUMIDIUM_RESOURCES_ROOT}" "resources/numidium.png")
copy_resource_file("logo/moon.png" "${NUMIDIUM_RESOURCES_ROOT}" "resources/logo/moon.png")
copy_resource_file("logo/star.png" "${NUMIDIUM_RESOURCES_ROOT}" "resources/logo/star.png")
copy_resource_file("launcher/images/numidium.png" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs/textures/numidium_loading_logo.png")
