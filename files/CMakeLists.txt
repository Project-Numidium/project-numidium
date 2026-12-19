add_subdirectory(shaders)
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
