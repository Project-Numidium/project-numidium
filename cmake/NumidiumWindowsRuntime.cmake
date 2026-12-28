# SPDX-License-Identifier: GPL-3.0-or-later
# Match the Windows SDK layout used by CI. Plugins loaded at runtime and
# their dependencies aren't all in the executables' import tables.
set(sdk "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
set(bin "${sdk}/$<$<CONFIG:Debug>:debug/>bin")
set(plugins "osgPlugins-${OPENSCENEGRAPH_VERSION}")
set(output "${RUNTIME_OUTPUT_DIRECTORY}")

add_custom_target(numidium-windows-runtime
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
    COMMAND "${CMAKE_COMMAND}" "-DBIN=${bin}" "-DOUTPUT=${output}" -P "${CMAKE_CURRENT_LIST_DIR}/CopyWindowsLibraries.cmake"
    VERBATIM
)
if(BUILD_COMPONENTS_TESTS)
    add_custom_command(TARGET numidium-windows-runtime POST_BUILD
        COMMAND "${CMAKE_COMMAND}" "-DBIN=${bin}/${plugins}" "-DOUTPUT=${output}/${plugins}"
            -P "${CMAKE_CURRENT_LIST_DIR}/CopyScenePlugins.cmake" VERBATIM)
endif()
add_dependencies(components numidium-windows-runtime)

if(TARGET Qt6::Widgets)
    set(qt_modules Core Gui Network Widgets Svg)
    if(BUILD_OPENCS OR BUILD_OPENCS_TESTS)
        list(APPEND qt_modules OpenGL OpenGLWidgets)
    endif()
    foreach(module IN LISTS qt_modules)
        add_custom_command(TARGET numidium-windows-runtime POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::${module}>" "${output}"
            VERBATIM)
    endforeach()

    function(stage_qt_plugin folder plugin)
        add_custom_command(TARGET numidium-windows-runtime POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}/${folder}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::${plugin}>" "${output}/${folder}"
            VERBATIM)
    endfunction()
    stage_qt_plugin(platforms QWindowsIntegrationPlugin)
    stage_qt_plugin(styles QWindowsVistaStylePlugin)
    stage_qt_plugin(imageformats QSvgPlugin)
    stage_qt_plugin(iconengines QSvgIconPlugin)
endif()
