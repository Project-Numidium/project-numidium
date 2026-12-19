if (NOT DEFINED NUMIDIUM_RESOURCES_ROOT)
    return()
endif()

set(LUA_API_FILES
    README.md
    coroutine.doclua
    global.doclua
    math.doclua
    string.doclua
    table.doclua
    numidium/ambient.lua
    numidium/animation.lua
    numidium/async.lua
    numidium/camera.lua
    numidium/content.lua
    numidium/core.lua
    numidium/debug.lua
    numidium/input.lua
    numidium/interfaces.lua
    numidium/markup.lua
    numidium/menu.lua
    numidium/nearby.lua
    numidium/postprocessing.lua
    numidium/self.lua
    numidium/storage.lua
    numidium/types.lua
    numidium/ui.lua
    numidium/util.lua
    numidium/vfs.lua
    numidium/world.lua
)

foreach (f ${LUA_API_FILES})
    copy_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/${f}" "${NUMIDIUM_RESOURCES_ROOT}" "resources/lua_api/${f}")
endforeach (f)
