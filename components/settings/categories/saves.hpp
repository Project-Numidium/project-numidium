#ifndef NUMIDIUM_COMPONENTS_SETTINGS_CATEGORIES_SAVES_H
#define NUMIDIUM_COMPONENTS_SETTINGS_CATEGORIES_SAVES_H

#include <components/settings/sanitizerimpl.hpp>
#include <components/settings/settingvalue.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace Settings
{
    struct SavesCategory : WithIndex
    {
        using WithIndex::WithIndex;

        SettingValue<bool> mAutosave{ mIndex, "Saves", "autosave" };
        SettingValue<int> mMaxQuicksaves{ mIndex, "Saves", "max quicksaves", makeMaxSanitizerInt(1) };
    };
}

#endif
