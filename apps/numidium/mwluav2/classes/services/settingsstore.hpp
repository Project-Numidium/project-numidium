#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SETTINGSSTORE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_SETTINGSSTORE_HPP

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <variant>

#include <components/sdlutil/vsyncmode.hpp>
#include <components/settings/categories.hpp>
#include <components/settings/windowmode.hpp>

#include "displayservice.hpp"

struct lua_State;

namespace LuaV2
{
    using SettingValue = std::variant<bool, int, float, std::string, std::monostate, Resolution, Settings::WindowMode,
        SDLUtil::VSyncMode>;

    std::size_t findSetting(std::string_view group, std::string_view name);
    SettingValue readAppliedSetting(std::size_t index);
    void pushSettingValue(lua_State* lua, const SettingValue& value);

    class SettingsStore
    {
    public:
        SettingValue read(std::size_t index) const;
        void queueWrite(lua_State* lua, std::size_t index, int valueIndex);
        void requestSave() { mSaveRequested = true; }
        void resetLighting();
        void apply();

    private:
        std::map<std::size_t, SettingValue> mPending;
        Settings::CategorySettingVector mTerrainChanges;
        bool mSaveRequested = false;
        bool mResetLighting = false;
    };
}

#endif
