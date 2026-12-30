#include "inputactionservice.hpp"
#include "playercontrolservice.hpp"

#include "../../bindingcontext.hpp"

#include "../../../mwbase/environment.hpp"
#include "../../../mwinput/actions.hpp"
#include <MyGUI_LanguageManager.h>
#include <algorithm>
#include <utility>
#include <fstream>
#include <iomanip>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    namespace
    {
        void cacheBindings(BindingContext& context);
        int registerAction(lua_State*);
        int setActionBinding(lua_State*);
        int getActionBinding(lua_State*);
        int isPressed(lua_State* lua);
        int wasPressed(lua_State* lua);
        int getValue(lua_State* lua);
        int getBindableActions(lua_State* state);
        int getBinding(lua_State* state);
        int cancelRebinding(lua_State* callback);
        int beginRebind(lua_State* state);
        int resetBindings(lua_State* state);
        int saveBindings(lua_State*);
    }

    void registerInputActionService(lua_State* lua, const std::shared_ptr<Screen>& screen, PlayerControlService& controls)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &controls);
        setFunction<isPressed>(lua, "IsPressed", 1);
        lua_pushlightuserdata(lua, &controls);
        setFunction<getValue>(lua, "GetValue", 1);
        lua_pushlightuserdata(lua, &controls);
        setFunction<wasPressed>(lua, "WasPressed", 1);
        setFunction<getBindableActions>(lua, "GetBindableActions");
        setFunction<getBinding>(lua, "GetBinding");
        auto& context = getBindingContext(*screen);
        cacheBindings(context);
        context.mBindingChanged = std::make_shared<Signal>();
        pushUserdata(lua, signalType, SignalHandle{ screen, context.mBindingChanged });
        lua_setfield(lua, -2, "BindingChanged");
        if (context.mApplication)
        {
            lua_pushlightuserdata(lua, &controls);
            setFunction<registerAction>(lua, "RegisterAction", 1);
            lua_pushlightuserdata(lua, &controls);
            setFunction<setActionBinding>(lua, "SetActionBinding", 1);
            lua_pushlightuserdata(lua, &controls);
            setFunction<getActionBinding>(lua, "GetActionBinding", 1);
            pushUserdata(lua, screenType, screen);
            setFunction<beginRebind>(lua, "BeginRebind", 1);
            setFunction<resetBindings>(lua, "ResetBindings");
            setFunction<saveBindings>(lua, "SaveBindings");
        }
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "InputActionService");
    }

    namespace
    {
        const char* bindingSetName(bool keyboard)
        {
            return keyboard ? "KeyboardMouse" : "Controller";
        }

        constexpr auto actionNames = [] {
            std::array<std::string_view, MWInput::A_Last> names{};
            names[MWInput::A_GameMenu] = "GameMenu";
            names[MWInput::A_Screenshot] = "Screenshot";
            names[MWInput::A_Inventory] = "Inventory";
            names[MWInput::A_Console] = "Console";
            names[MWInput::A_MoveLeft] = "MoveLeft";
            names[MWInput::A_MoveRight] = "MoveRight";
            names[MWInput::A_MoveForward] = "MoveForward";
            names[MWInput::A_MoveBackward] = "MoveBackward";
            names[MWInput::A_Activate] = "Activate";
            names[MWInput::A_Use] = "Use";
            names[MWInput::A_Jump] = "Jump";
            names[MWInput::A_AutoMove] = "AutoMove";
            names[MWInput::A_Rest] = "Rest";
            names[MWInput::A_Journal] = "Journal";
            names[MWInput::A_Run] = "Run";
            names[MWInput::A_CycleSpellLeft] = "CycleSpellLeft";
            names[MWInput::A_CycleSpellRight] = "CycleSpellRight";
            names[MWInput::A_CycleWeaponLeft] = "CycleWeaponLeft";
            names[MWInput::A_CycleWeaponRight] = "CycleWeaponRight";
            names[MWInput::A_AlwaysRun] = "AlwaysRun";
            names[MWInput::A_Sneak] = "Sneak";
            names[MWInput::A_QuickSave] = "QuickSave";
            names[MWInput::A_QuickLoad] = "QuickLoad";
            names[MWInput::A_QuickMenu] = "QuickMenu";
            names[MWInput::A_ToggleWeapon] = "ToggleWeapon";
            names[MWInput::A_ToggleSpell] = "ToggleSpell";
            names[MWInput::A_TogglePOV] = "TogglePOV";
            names[MWInput::A_QuickKey1] = "QuickKey1";
            names[MWInput::A_QuickKey2] = "QuickKey2";
            names[MWInput::A_QuickKey3] = "QuickKey3";
            names[MWInput::A_QuickKey4] = "QuickKey4";
            names[MWInput::A_QuickKey5] = "QuickKey5";
            names[MWInput::A_QuickKey6] = "QuickKey6";
            names[MWInput::A_QuickKey7] = "QuickKey7";
            names[MWInput::A_QuickKey8] = "QuickKey8";
            names[MWInput::A_QuickKey9] = "QuickKey9";
            names[MWInput::A_QuickKey10] = "QuickKey10";
            names[MWInput::A_QuickKeysMenu] = "QuickKeysMenu";
            names[MWInput::A_ToggleHUD] = "ToggleHUD";
            names[MWInput::A_ToggleDebug] = "ToggleDebug";
            names[MWInput::A_LookUpDown] = "LookUpDown";
            names[MWInput::A_LookLeftRight] = "LookLeftRight";
            names[MWInput::A_MoveForwardBackward] = "MoveForwardBackward";
            names[MWInput::A_MoveLeftRight] = "MoveLeftRight";
            names[MWInput::A_ZoomIn] = "ZoomIn";
            names[MWInput::A_ZoomOut] = "ZoomOut";
            names[MWInput::A_TogglePostProcessorHUD] = "TogglePostProcessorHUD";
            return names;
        }();

        PlayerControlService& profile(lua_State* lua)
        {
            return *static_cast<PlayerControlService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        bool readBindingSet(lua_State* lua, int index);

        bool validToken(std::string_view token, bool keyboard)
        {
            return token.size() <= 80 && token.find_first_of("\r\n") == token.npos
                && (token.empty() || (keyboard ? token.starts_with("Key:") || token.starts_with("Mouse:")
                                               : token.starts_with("Button:") || token.starts_with("Axis:")));
        }

        using Overrides = std::map<std::string, std::pair<std::string, std::string>>;

        Overrides readOverrides(const std::filesystem::path& path)
        {
            Overrides result;
            std::ifstream input(path);
            std::string name, key, pad;
            while (input >> std::quoted(name) >> std::quoted(key) >> std::quoted(pad))
                if (validToken(key, true) && validToken(pad, false))
                    result[name] = { key, pad };
            return result;
        }

        int registerAction(lua_State* lua)
        {
            auto& service = profile(lua);
            const std::string id(checkString(lua, 2));
            if (id.empty() || id.size() > 80 || id.find_first_of("\r\n") != id.npos
                || service.mProfile.size() >= 128 || service.mProfile.contains(id))
                throw std::invalid_argument("Invalid or duplicate profile action");
            const std::string key(checkString(lua, 3)), pad(checkString(lua, 4));
            if (!validToken(key, true) || !validToken(pad, false))
                throw std::invalid_argument("Invalid default input token");
            PlayerControlService::Action action{ { key, key }, { pad, pad } };
            const auto overrides = readOverrides(service.mBindingFile);
            if (const auto it = overrides.find(id); it != overrides.end())
            {
                action.mKeyboard.mValue = it->second.first;
                action.mController.mValue = it->second.second;
            }
            service.mProfile.emplace(id, std::move(action));
            return 0;
        }

        auto& binding(lua_State* lua)
        {
            auto& action = profile(lua).mProfile.at(std::string(checkString(lua, 2)));
            return readBindingSet(lua, 3) ? action.mKeyboard : action.mController;
        }

        int getActionBinding(lua_State* lua)
        {
            pushString(lua, binding(lua).mValue);
            return 1;
        }

        int setActionBinding(lua_State* lua)
        {
            auto& service = profile(lua);
            auto updated = service.mProfile;
            const bool keyboard = readBindingSet(lua, 3);
            auto& action = updated.at(std::string(checkString(lua, 2)));
            auto& target = keyboard ? action.mKeyboard : action.mController;
            std::string token = lua_isnoneornil(lua, 4) ? target.mDefault : std::string(checkString(lua, 4));
            if (!validToken(token, keyboard))
                throw std::invalid_argument("Invalid input token");
            for (auto& [id, entry] : updated)
            {
                auto& other = keyboard ? entry.mKeyboard : entry.mController;
                if (&other != &target && !token.empty() && other.mValue == token)
                    other.mValue = target.mValue;
            }
            target.mValue = std::move(token);
            auto overrides = readOverrides(service.mBindingFile);
            for (const auto& [id, entry] : updated)
                overrides[id] = { entry.mKeyboard.mValue, entry.mController.mValue };
            auto temporary = service.mBindingFile;
            temporary += ".tmp";
            std::ofstream out(temporary);
            for (const auto& [id, pair] : overrides)
                out << std::quoted(id) << ' ' << std::quoted(pair.first) << ' ' << std::quoted(pair.second) << '\n';
            out.close();
            if (!out)
                throw std::runtime_error("Unable to save action bindings");
            std::filesystem::rename(temporary, service.mBindingFile);
            service.mProfile.swap(updated);
            service.releaseActions();
            return 0;
        }

        int readAction(lua_State* lua)
        {
            const auto id = checkString(lua, 2);
            const auto it = std::ranges::find(actionNames, id);
            if (id.empty() || it == actionNames.end())
                throw std::invalid_argument(std::format("Unknown action '{}'", id));
            return static_cast<int>(it - actionNames.begin());
        }

        int isPressed(lua_State* lua)
        {
            const auto& registered = profile(lua).mProfile;
            if (auto it = registered.find(checkString(lua, 2)); it != registered.end())
            {
                lua_pushboolean(lua, it->second.held());
                return 1;
            }
            const auto& controls = *static_cast<PlayerControlService*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto id = readAction(lua);
            lua_pushboolean(lua, MWBase::Environment::get().getInputManager()->actionIsActive(id)
                || controls.alternateHeld(actionNames[id]));
            return 1;
        }

        int wasPressed(lua_State* lua)
        {
            const auto& registered = profile(lua).mProfile;
            if (auto it = registered.find(checkString(lua, 2)); it != registered.end())
            {
                lua_pushboolean(lua, it->second.mPressed);
                return 1;
            }
            const auto& controls = *static_cast<PlayerControlService*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto id = readAction(lua);
            lua_pushboolean(lua, controls.wasPressed(id) || controls.alternatePressed(actionNames[id]));
            return 1;
        }

        int getValue(lua_State* lua)
        {
            const auto& registered = profile(lua).mProfile;
            if (auto it = registered.find(checkString(lua, 2)); it != registered.end())
            {
                lua_pushnumber(lua, it->second.held());
                return 1;
            }
            const int id = readAction(lua);
            const auto value = MWBase::Environment::get().getInputManager()->getActionValue(id);
            const bool axis = id == MWInput::A_MoveForwardBackward || id == MWInput::A_MoveLeftRight
                || id == MWInput::A_LookUpDown || id == MWInput::A_LookLeftRight;
            lua_pushnumber(lua, axis ? 2 * value - 1 : value);
            return 1;
        }

        const std::initializer_list<int>& bindableActions(MWBase::InputManager& input, bool keyboard)
        {
            return keyboard ? input.getActionKeySorting() : input.getActionControllerSorting();
        }

        bool readBindingSet(lua_State* lua, int index)
        {
            const auto value = checkString(lua, index);
            if (value == "KeyboardMouse")
                return true;
            if (value == "Controller")
                return false;
            throw std::runtime_error("Expected KeyboardMouse or Controller binding set");
        }

        int readBindableAction(lua_State* lua, bool keyboard, MWBase::InputManager& input)
        {
            const auto id = checkString(lua, 2);
            const auto& actions = bindableActions(input, keyboard);
            const auto found = std::ranges::find_if(actions, [&](int action) { return actionNames[action] == id; });
            if (found == actions.end())
                throw std::runtime_error(
                    std::format("Action '{}' is unavailable for {}", id, bindingSetName(keyboard)));
            return *found;
        }

        std::string translatedInputLabel(std::string_view label)
        {
            return MyGUI::LanguageManager::getInstance().replaceTags(MyGUI::UString(label)).asUTF8();
        }

        void cacheBindings(BindingContext& context)
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            context.mBindingRevision = input.getBindingRevision();
            for (const bool keyboard : { true, false })
                for (const int action : bindableActions(input, keyboard))
                    context.mBindings.emplace(std::pair{ action, keyboard }, input.getActionBinding(action, keyboard));
        }

        int getBindableActions(lua_State* state)
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            const auto& actions = bindableActions(input, readBindingSet(state, 2));
            lua_createtable(state, static_cast<int>(actions.size()), 0);
            int index = 0;
            for (const int action : actions)
            {
                const auto description = input.getActionDescription(action);
                if (description.empty())
                    continue;
                lua_createtable(state, 0, 2);
                pushString(state, actionNames[action]);
                lua_setfield(state, -2, "Id");
                pushString(state, translatedInputLabel(description));
                lua_setfield(state, -2, "DisplayName");
                lua_setreadonly(state, -1, true);
                lua_rawseti(state, -2, ++index);
            }
            lua_setreadonly(state, -1, true);
            return 1;
        }

        int getBinding(lua_State* state)
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            const bool keyboard = readBindingSet(state, 3);
            const auto binding = input.getActionBinding(readBindableAction(state, keyboard, input), keyboard);
            if (!binding)
            {
                lua_pushnil(state);
                return 1;
            }
            lua_createtable(state, 0, 3);
            pushString(state, binding->mKind);
            lua_setfield(state, -2, "Kind");
            lua_pushinteger(state, binding->mCode);
            lua_setfield(state, -2, "Code");
            pushString(state,
                binding->mKind == "MouseButton" ? translatedInputLabel(binding->mDisplayName) : binding->mDisplayName);
            lua_setfield(state, -2, "DisplayName");
            lua_setreadonly(state, -1, true);
            return 1;
        }

        int cancelRebinding(lua_State* callback)
        {
            const auto& screen = handle<std::shared_ptr<Screen>>(callback, lua_upvalueindex(1), screenType);
            auto& session = getBindingContext(*screen);
            if (session.mRebindSerial == lua_tointeger(callback, lua_upvalueindex(2)))
                session.cancelRebind();
            return 0;
        }

        int beginRebind(lua_State* state)
        {
            const auto& screen = handle<std::shared_ptr<Screen>>(state, lua_upvalueindex(1), screenType);
            auto& script = getBindingContext(*screen);
            if (script.mRebindResult)
                throw std::runtime_error("An input rebind is already in progress");
            auto& input = *MWBase::Environment::get().getInputManager();
            const bool keyboard = readBindingSet(state, 3);
            const int action = readBindableAction(state, keyboard, input);
            script.mRebindResult = input.beginRebind(action, keyboard);
            script.mRebindSignal = std::make_shared<Signal>();
            lua_createtable(state, 0, 2);
            pushUserdata(state, signalType, SignalHandle{ screen, script.mRebindSignal });
            lua_setfield(state, -2, "Finished");
            lua_pushvalue(state, lua_upvalueindex(1));
            lua_pushinteger(state, ++script.mRebindSerial);
            setFunction<cancelRebinding>(state, "Cancel", 2);
            lua_setreadonly(state, -1, true);
            return 1;
        }

        int resetBindings(lua_State* state)
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            if (input.isRebinding())
                throw std::runtime_error("Finish or cancel the active input rebind first");
            if (readBindingSet(state, 2))
                input.resetToDefaultKeyBindings();
            else
                input.resetToDefaultControllerBindings();
            return 0;
        }

        int saveBindings(lua_State*)
        {
            MWBase::Environment::get().getInputManager()->saveBindings();
            return 0;
        }
    }

    void BindingContext::cancelRebind()
    {
        if (mRebindResult && *mRebindResult == MWBase::RebindResult::Pending)
            MWBase::Environment::get().getInputManager()->cancelRebind();
    }

    void BindingContext::dispatchBindingChanges(lua_State* lua)
    {
        if (mBindingChanged && mBindingChanged->connected())
        {
            auto& input = *MWBase::Environment::get().getInputManager();
            const auto revision = input.getBindingRevision();
            if (revision != mBindingRevision)
            {
                mBindingRevision = revision;
                std::vector<BindingChange> changes;
                for (const bool keyboard : { true, false })
                    for (const int action : bindableActions(input, keyboard))
                    {
                        auto value = input.getActionBinding(action, keyboard);
                        auto& cached = mBindings[{ action, keyboard }];
                        if (cached != value)
                        {
                            cached = std::move(value);
                            changes.push_back({ actionNames[action], keyboard });
                        }
                    }
                for (const auto& change : changes)
                    mBindingChanged->emit(lua, change);
            }
        }
        if (!mRebindResult || *mRebindResult == MWBase::RebindResult::Pending)
            return;
        auto result = std::exchange(mRebindResult, {});
        auto signal = std::exchange(mRebindSignal, {});
        signal->emit(lua, *result);
        signal->close();
    }
}
