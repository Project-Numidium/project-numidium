#include "saveservice.hpp"

#include "../../bindingcontext.hpp"
#include "../ui.hpp"

#include <format>
#include <utility>

#include <MyGUI_LanguageManager.h>

#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/statemanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwworld/datetimemanager.hpp"
#include "../../../mwworld/timestamp.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getSuggestedName(lua_State* state);
    }

    void registerSaveService(lua_State* lua, bool nativeCalendar)
    {
        lua_newtable(lua);
        lua_pushboolean(lua, nativeCalendar);
        setFunction<getSuggestedName>(lua, "GetSuggestedName", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "SaveService");
    }

    void dispatchSaveCompletion(lua_State* lua, BindingContext& context)
    {
        using Result = MWBase::StateManager::SaveResult;
        if (!context.mSaveResult || *context.mSaveResult == Result::Pending)
            return;
        const auto result = *std::exchange(context.mSaveResult, {});
        auto signal = std::exchange(context.mSaveCompleted, {});
        std::string message;
        switch (result)
        {
            case Result::Saved:
                message = "Saved";
                break;
            case Result::Denied:
                message = "SaveGameDenied";
                break;
            case Result::SlotMissing:
                message = "SaveNotFound";
                break;
            default:
                message = "SaveWriteFailed";
                break;
        }
        signal->emit(lua, message);
        signal->close();
    }

    namespace
    {
        int getSuggestedName(lua_State* state)
        {
            if (!lua_toboolean(state, lua_upvalueindex(1)) || !Settings::gui().mControllerMenus
                || MWBase::Environment::get().getStateManager()->getState() != MWBase::StateManager::State_Running)
                lua_pushnil(state);
            else
            {
                const auto& time = *MWBase::Environment::get().getWorld()->getTimeManager();
                const auto timestamp = time.getTimeStamp();
                const auto date = time.getEpochTimeStamp();
                const auto name = std::format("#{{Calendar:day}} {} - {} {} {}", timestamp.getDay(), date.mDay,
                    time.getMonthName(), time.formatTimeOfDay(timestamp.getHour()));
                pushString(state, MyGUI::LanguageManager::getInstance().replaceTags(name).asUTF8());
            }
            return 1;
        }
    }
}
