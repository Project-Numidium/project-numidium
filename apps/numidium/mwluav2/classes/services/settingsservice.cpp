#include "settingsservice.hpp"

#include "../../bindingcontext.hpp"
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    namespace
    {
        constexpr char settingsGroupType[] = "LuaV2.SettingsGroup";

        struct SettingsGroup
        {
            std::weak_ptr<Screen> mScreen;
            std::string_view mName;
        };

        int indexSettings(lua_State* lua);
        int assignSettings(lua_State* lua);
        int getChangedSignal(lua_State* state);
        int resetLightingDefaults(lua_State* state);
        int saveSettings(lua_State* state);
    }

    void registerSettingsGroup(lua_State* lua)
    {
        beginMetatable(lua, settingsGroupType);
        setFunction<indexSettings>(lua, "__index");
        setFunction<assignSettings>(lua, "__newindex");
        lua_pop(lua, 1);
    }

    void registerSettingsService(lua_State* lua, const std::shared_ptr<Screen>& screen)
    {
        lua_newtable(lua);
        for (const char* name : { "Audio", "Interface", "Gameplay", "Input", "Language", "Video", "Camera", "Graphics",
                 "Terrain", "Water", "Lighting", "Shadows" })
        {
            pushUserdata(lua, settingsGroupType, SettingsGroup{ screen, name });
            lua_setfield(lua, -2, name);
        }
        if (getBindingContext(*screen).mApplication)
        {
            pushUserdata(lua, screenType, screen);
            setFunction<saveSettings>(lua, "Save", 1);
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "SettingsService");
    }

    namespace
    {
        int indexSettings(lua_State* lua)
        {
            const auto& group = handle<SettingsGroup>(lua, 1, settingsGroupType);
            auto screen = group.mScreen.lock();
            if (!screen)
                throw std::runtime_error("SettingsService is closed");
            auto& context = getBindingContext(*screen);
            const auto key = checkString(lua, 2);
            if (key == "GetChangedSignal")
            {
                pushFunction<getChangedSignal>(lua);
            }
            else if (key == "ResetToDefaults" && group.mName == "Lighting" && context.mApplication)
            {
                pushFunction<resetLightingDefaults>(lua);
            }
            else
                pushSettingValue(lua, context.mSettings.read(findSetting(group.mName, key)));
            return 1;
        }

        int assignSettings(lua_State* lua)
        {
            const auto& group = handle<SettingsGroup>(lua, 1, settingsGroupType);
            auto screen = group.mScreen.lock();
            if (!screen || !getBindingContext(*screen).mApplication)
                throw std::runtime_error("Only application scripts can change settings");
            getBindingContext(*screen).mSettings.queueWrite(lua, findSetting(group.mName, checkString(lua, 2)), 3);
            return 0;
        }

        int getChangedSignal(lua_State* state)
        {
            const auto& settings = handle<SettingsGroup>(state, 1, settingsGroupType);
            auto target = settings.mScreen.lock();
            if (!target)
                throw std::runtime_error("SettingsService is closed");
            const auto index = findSetting(settings.mName, checkString(state, 2));
            pushUserdata(state, signalType, SignalHandle{ target, getBindingContext(*target).watchSetting(index) });
            return 1;
        }

        int resetLightingDefaults(lua_State* state)
        {
            const auto& group = handle<SettingsGroup>(state, 1, settingsGroupType);
            const auto target = group.mScreen.lock();
            if (!target || !getBindingContext(*target).mApplication || group.mName != "Lighting")
                throw std::runtime_error("Expected a application Lighting settings group");
            getBindingContext(*target).mSettings.resetLighting();
            return 0;
        }

        int saveSettings(lua_State* state)
        {
            getBindingContext(*handle<std::shared_ptr<Screen>>(state, lua_upvalueindex(1), screenType))
                .mSettings.requestSave();
            return 0;
        }
    }

    std::shared_ptr<Signal> BindingContext::watchSetting(std::size_t index)
    {
        const auto found = mSettingWatches.find(index);
        if (found != mSettingWatches.end())
            return found->second.mSignal;
        auto signal = std::make_shared<Signal>();
        mSettingWatches.emplace(index, SettingWatch{ signal, readAppliedSetting(index) });
        return signal;
    }

    void BindingContext::dispatchSettingChanges(lua_State* lua)
    {
        for (auto& [index, watch] : mSettingWatches)
        {
            const auto value = readAppliedSetting(index);
            if (value != watch.mLastValue)
                watch.mSignal->emit(lua, SettingChange{ value, std::exchange(watch.mLastValue, value) });
        }
    }
}
