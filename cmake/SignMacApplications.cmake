# This script re-signs Numidium.app and Numidium-CS.app after CPack packages them. This is necessary because CPack modifies
# the library references used by Numidium to App relative paths, invalidating the code signature.

# Obviously, we only need to run this on Apple targets.
if (APPLE)
    set(NUMIDIUM_APP "Numidium")
    set(NUMIDIUM_CS_APP "Numidium-CS")

    set(APPLICATIONS "${NUMIDIUM_APP}" "${NUMIDIUM_CS_APP}")
    foreach(app_name IN LISTS APPLICATIONS)
        set(FULL_APP_PATH "${CPACK_TEMPORARY_INSTALL_DIRECTORY}/ALL_IN_ONE/${app_name}.app")
        message(STATUS "Re-signing ${app_name}.app")
        execute_process(COMMAND "codesign" "--force" "--deep" "-s" "-" "${FULL_APP_PATH}")
    endforeach(app_name)
endif (APPLE)