if (NOT DEFINED NUMIDIUM_RESOURCES_ROOT)
    return()
endif()

set(BUILTIN_DATA_MW_FILES
    # Month names and date formatting
    l10n/Calendar/de.yaml
    l10n/Calendar/en.yaml
    l10n/Calendar/gmst.yaml
    l10n/Calendar/ru.yaml
    l10n/Calendar/sv.yaml
    l10n/Calendar/fr.yaml
    l10n/Calendar/pl.yaml

    # Generic UI messages that can be reused by mods
    l10n/Interface/gmst.yaml

    # L10n for game-specific mechanics
    l10n/Mechanics/gmst.yaml

    # L10n for Numidium menus and non-game-specific messages
    l10n/NumidiumEngine/gmst.yaml

    # Game-specific settings for calendar.lua
    numidium_aux/calendarconfig.lua

    scripts/numidium/cellhandlers.lua
    scripts/numidium/weather.lua
    scripts/numidium/combat/common.lua
    scripts/numidium/combat/global.lua
    scripts/numidium/combat/local.lua
    scripts/numidium/combat/settingspage.lua
    scripts/numidium/music/helpers.lua
    scripts/numidium/music/music.lua
    scripts/numidium/music/settings.lua
    scripts/numidium/playerskillhandlers.lua
    scripts/numidium/spellcasting/common.lua
    scripts/numidium/spellcasting/global.lua
    scripts/numidium/spellcasting/local.lua
    scripts/numidium/spellcasting/lockable.lua
)

foreach (f ${BUILTIN_DATA_MW_FILES})
    copy_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/${f}" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs-mw/${f}")
endforeach (f)

# Concat data/builtin.nscripts and data-mw/builtin.nscripts.in to create vfs-mw/builtin.nscripts
set(builtinBase "${CMAKE_CURRENT_SOURCE_DIR}/../data/builtin.nscripts")

# https://gitlab.kitware.com/cmake/cmake/-/issues/20181
if (NOT CMAKE_GENERATOR MATCHES "Ninja")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${builtinBase}")
endif()

file(READ "${builtinBase}" BUILTIN_SCRIPTS)
configure_resource_file("${CMAKE_CURRENT_SOURCE_DIR}/builtin.nscripts.in" "${NUMIDIUM_RESOURCES_ROOT}" "resources/vfs-mw/builtin.nscripts")
