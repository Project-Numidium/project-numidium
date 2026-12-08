#include "inputbindings.hpp"

#include "nativefunction.hpp"

#include <glm/vec2.hpp>

#include <SDL_events.h>
#include <SDL_gamecontroller.h>
#include <SDL_mouse.h>

#include <components/lua/inputactions.hpp>
#include <components/lua/luastate.hpp>
#include <components/sdlutil/events.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwinput/actions.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Action = LuaUtil::InputAction::Registry;
        using Trigger = LuaUtil::InputTrigger::Registry;

        template <class Info>
        void pushInfo(lua_State* lua, std::optional<Info> info)
        {
            if (!info)
            {
                lua_pushnil(lua);
                return;
            }
            const char* type = typeid(Info).name();
            if (luaL_newmetatable(lua, type))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& value = *static_cast<const Info*>(luaL_checkudata(state, 1, typeid(Info).name()));
                    const auto key = checkString(state, 2);
                    if (key == "key")
                        pushString(state, value.mKey);
                    else if (key == "name")
                        pushString(state, value.mName);
                    else if (key == "description")
                        pushString(state, value.mDescription);
                    else if (key == "l10n")
                        pushString(state, value.mL10n);
                    else if constexpr (std::is_same_v<Info, LuaUtil::InputAction::Info>)
                    {
                        if (key == "type")
                            lua_pushinteger(state, static_cast<int>(value.mType));
                        else if (key == "defaultValue")
                            LuaUtil::InputAction::pushValue(state, value.mDefaultValue);
                        else
                            lua_pushnil(state);
                    }
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, type, std::move(*info));
        }

        template <class Registry>
        Registry& readRegistry(lua_State* lua)
        {
            return **static_cast<Registry**>(luaL_checkudata(lua, 1, typeid(Registry).name()));
        }

        template <class Registry>
        void setRegistry(lua_State* lua, const char* name, Registry& registry)
        {
            const auto* type = typeid(Registry).name();
            if (luaL_newmetatable(lua, type))
            {
                setFunction<+[](lua_State* state) -> int {
                    pushInfo(state, readRegistry<Registry>(state)[checkString(state, 2)]);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    pushFunction<+[](lua_State* iter) -> int {
                        auto& source = readRegistry<Registry>(iter);
                        const auto key
                            = lua_isnoneornil(iter, 2) ? source.firstKey() : source.nextKey(checkString(iter, 2));
                        if (!key)
                            return 0;
                        pushString(iter, *key);
                        pushInfo(iter, source[*key]);
                        return 2;
                    }>(state);
                    lua_pushvalue(state, 1);
                    lua_pushnil(state);
                    return 3;
                }>(lua, "__pairs");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, type, &registry);
            lua_setfield(lua, -2, name);
        }
    }

    void pushInputPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        constexpr char cache[] = "OpenMW.Input.Packages";
        lua_getfield(lua, LUA_REGISTRYINDEX, cache);
        if (lua_isnil(lua, -1))
        {
            lua_pop(lua, 1);
            lua_newtable(lua);
            lua_pushvalue(lua, -1);
            lua_setfield(lua, LUA_REGISTRYINDEX, cache);
        }
        const int key = static_cast<int>(context.mType);
        lua_rawgeti(lua, -1, key);
        if (!lua_isnil(lua, -1))
        {
            lua_remove(lua, -2);
            return;
        }
        lua_pop(lua, 1);
        lua_newtable(lua);
        auto input = MWBase::Environment::get().getInputManager();

        Native::constants(lua, "ACTION_TYPE",
            {
                { "Boolean", static_cast<int>(LuaUtil::InputAction::Type::Boolean) },
                { "Number", static_cast<int>(LuaUtil::InputAction::Type::Number) },
                { "Range", static_cast<int>(LuaUtil::InputAction::Type::Range) },
            });

        setRegistry(lua, "actions", context.mLuaManager->inputActions());
        Native::bind(lua, "registerAction",
            [manager = context.mLuaManager, persistent = context.mType == Context::Menu](Native::Table options) {
                LuaUtil::InputAction::Info parsedOptions;
                parsedOptions.mKey = options.get<std::string_view>("key");
                parsedOptions.mType = options.get<LuaUtil::InputAction::Type>("type");
                parsedOptions.mL10n = options.get<std::string_view>("l10n");
                parsedOptions.mName = options.get<std::string_view>("name");
                parsedOptions.mDescription = options.get<std::string_view>("description");
                {
                    const StackGuard stack(options.lua);
                    lua_getfield(options.lua, options.index, "defaultValue");
                    parsedOptions.mDefaultValue = LuaUtil::InputAction::captureValue(options.lua, -1);
                }
                parsedOptions.mPersistent = persistent;
                manager->inputActions().insert(std::move(parsedOptions));
            });
        Native::bind(lua, "bindAction",
            [manager = context.mLuaManager](
                std::string_view key, const Native::Table& callback, Native::Table dependencies) {
                std::vector<std::string_view> parsedDependencies;
                StackGuard stack(dependencies.lua);
                const auto count = lua_objlen(dependencies.lua, dependencies.index);
                parsedDependencies.reserve(count);
                for (size_t i = 1; i <= count; ++i)
                {
                    lua_pushinteger(dependencies.lua, static_cast<int>(i));
                    lua_gettable(dependencies.lua, dependencies.index);
                    if (lua_type(dependencies.lua, -1) != LUA_TSTRING)
                        throw std::domain_error("The dependencies argument must be a list of Action keys");
                    parsedDependencies.push_back(checkString(dependencies.lua, -1));
                    lua_pop(dependencies.lua, 1);
                }
                if (!manager->inputActions().bind(
                        key, LuaUtil::Callback::fromLua(callback.lua, callback.index), parsedDependencies))
                    throw std::domain_error("Cyclic action binding");
            });
        Native::bind(lua, "registerActionHandler",
            [manager = context.mLuaManager](std::string_view key, const Native::Table& callback) {
                manager->inputActions().registerHandler(key, LuaUtil::Callback::fromLua(callback.lua, callback.index));
            });
        const auto setActionGetter = [lua, manager = context.mLuaManager](
                                         const char* name, LuaUtil::InputAction::Type type) {
            lua_pushlightuserdata(lua, manager);
            lua_pushinteger(lua, static_cast<int>(type));
            setFunction<+[](lua_State* state) -> int {
                auto& mgr = *static_cast<LuaManager*>(lua_touserdata(state, lua_upvalueindex(1)));
                const auto kind = static_cast<LuaUtil::InputAction::Type>(lua_tointeger(state, lua_upvalueindex(2)));
                LuaUtil::InputAction::pushValue(state, mgr.inputActions().valueOfType(checkString(state, 1), kind));
                return 1;
            }>(lua, name, 2);
        };
        setActionGetter("getBooleanActionValue", LuaUtil::InputAction::Type::Boolean);
        setActionGetter("getNumberActionValue", LuaUtil::InputAction::Type::Number);
        setActionGetter("getRangeActionValue", LuaUtil::InputAction::Type::Range);

        setRegistry(lua, "triggers", context.mLuaManager->inputTriggers());
        Native::bind(lua, "registerTrigger",
            [manager = context.mLuaManager, persistent = context.mType == Context::Menu](Native::Table options) {
                LuaUtil::InputTrigger::Info parsedOptions;
                parsedOptions.mKey = options.get<std::string_view>("key");
                parsedOptions.mL10n = options.get<std::string_view>("l10n");
                parsedOptions.mName = options.get<std::string_view>("name");
                parsedOptions.mDescription = options.get<std::string_view>("description");
                parsedOptions.mPersistent = persistent;
                manager->inputTriggers().insert(std::move(parsedOptions));
            });
        Native::bind(lua, "registerTriggerHandler",
            [manager = context.mLuaManager](std::string_view key, const Native::Table& callback) {
                manager->inputTriggers().registerHandler(key, LuaUtil::Callback::fromLua(callback.lua, callback.index));
            });
        Native::bind(lua, "activateTrigger",
            [manager = context.mLuaManager](std::string_view key) { manager->inputTriggers().activate(key); });

        Native::bind(lua, "isIdle", [input]() { return input->isIdle(); });
        Native::bind(lua, "isActionPressed", [input](int action) { return input->actionIsActive(action); });
        Native::bind(lua, "isKeyPressed", [](SDL_Scancode code) -> bool {
            int maxCode;
            const auto* state = SDL_GetKeyboardState(&maxCode);
            if (code >= 0 && code < maxCode)
                return state[code] != 0;
            else
                return false;
        });
        Native::bind(lua, "isShiftPressed", []() -> bool { return SDL_GetModState() & KMOD_SHIFT; });
        Native::bind(lua, "isCtrlPressed", []() -> bool { return SDL_GetModState() & KMOD_CTRL; });
        Native::bind(lua, "isAltPressed", []() -> bool { return SDL_GetModState() & KMOD_ALT; });
        Native::bind(lua, "isSuperPressed", []() -> bool { return SDL_GetModState() & KMOD_GUI; });
        Native::bind(lua, "isControllerButtonPressed", [input](int button) {
            return input->isControllerButtonPressed(static_cast<SDL_GameControllerButton>(button));
        });
        Native::bind(lua, "isMouseButtonPressed",
            [](int button) -> bool { return SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON(button); });
        Native::bind(lua, "_isGamepadCursorActive", [input]() -> bool { return input->isGamepadGuiCursorEnabled(); });
        Native::bind(lua, "_isControllerMenusEnabled", []() -> bool { return Settings::gui().mControllerMenus; });
        Native::bind(lua, "_setGamepadCursorActive", [input](bool v) {
            input->setGamepadGuiCursorEnabled(v);
            MWBase::Environment::get().getWindowManager()->setCursorActive(v);
        });
        Native::bind(lua, "getMouseMoveX", [input]() { return input->getMouseMoveX(); });
        Native::bind(lua, "getMouseMoveY", [input]() { return input->getMouseMoveY(); });
        Native::bind(lua, "getAxisValue", [input](int axis) {
            if (axis < SDL_CONTROLLER_AXIS_MAX)
                return input->getControllerAxisValue(static_cast<SDL_GameControllerAxis>(axis));
            else
                return input->getActionValue(axis - SDL_CONTROLLER_AXIS_MAX) * 2 - 1;
        });

        // input.CONTROL_SWITCH is deprecated, remove after releasing 0.49
        Native::bind(lua, "getControlSwitch", [input](std::string_view key) { return input->getControlSwitch(key); });
        Native::bind(
            lua, "setControlSwitch", [input](std::string_view key, bool v) { input->toggleControlSwitch(key, v); });

        Native::bind(lua, "getKeyName", [](SDL_Scancode code) { return SDL_GetScancodeName(code); });

        Native::constants(lua, "ACTION",
            {
                { "GameMenu", static_cast<int>(MWInput::A_GameMenu) },
                { "Screenshot", static_cast<int>(MWInput::A_Screenshot) },
                { "Inventory", static_cast<int>(MWInput::A_Inventory) },
                { "Console", static_cast<int>(MWInput::A_Console) },

                { "MoveLeft", static_cast<int>(MWInput::A_MoveLeft) },
                { "MoveRight", static_cast<int>(MWInput::A_MoveRight) },
                { "MoveForward", static_cast<int>(MWInput::A_MoveForward) },
                { "MoveBackward", static_cast<int>(MWInput::A_MoveBackward) },

                { "Activate", static_cast<int>(MWInput::A_Activate) },
                { "Use", static_cast<int>(MWInput::A_Use) },
                { "Jump", static_cast<int>(MWInput::A_Jump) },
                { "AutoMove", static_cast<int>(MWInput::A_AutoMove) },
                { "Rest", static_cast<int>(MWInput::A_Rest) },
                { "Journal", static_cast<int>(MWInput::A_Journal) },
                { "Run", static_cast<int>(MWInput::A_Run) },
                { "CycleSpellLeft", static_cast<int>(MWInput::A_CycleSpellLeft) },
                { "CycleSpellRight", static_cast<int>(MWInput::A_CycleSpellRight) },
                { "CycleWeaponLeft", static_cast<int>(MWInput::A_CycleWeaponLeft) },
                { "CycleWeaponRight", static_cast<int>(MWInput::A_CycleWeaponRight) },
                { "AlwaysRun", static_cast<int>(MWInput::A_AlwaysRun) },
                { "Sneak", static_cast<int>(MWInput::A_Sneak) },

                { "QuickSave", static_cast<int>(MWInput::A_QuickSave) },
                { "QuickLoad", static_cast<int>(MWInput::A_QuickLoad) },
                { "QuickMenu", static_cast<int>(MWInput::A_QuickMenu) },
                { "ToggleWeapon", static_cast<int>(MWInput::A_ToggleWeapon) },
                { "ToggleSpell", static_cast<int>(MWInput::A_ToggleSpell) },
                { "TogglePOV", static_cast<int>(MWInput::A_TogglePOV) },

                { "QuickKey1", static_cast<int>(MWInput::A_QuickKey1) },
                { "QuickKey2", static_cast<int>(MWInput::A_QuickKey2) },
                { "QuickKey3", static_cast<int>(MWInput::A_QuickKey3) },
                { "QuickKey4", static_cast<int>(MWInput::A_QuickKey4) },
                { "QuickKey5", static_cast<int>(MWInput::A_QuickKey5) },
                { "QuickKey6", static_cast<int>(MWInput::A_QuickKey6) },
                { "QuickKey7", static_cast<int>(MWInput::A_QuickKey7) },
                { "QuickKey8", static_cast<int>(MWInput::A_QuickKey8) },
                { "QuickKey9", static_cast<int>(MWInput::A_QuickKey9) },
                { "QuickKey10", static_cast<int>(MWInput::A_QuickKey10) },
                { "QuickKeysMenu", static_cast<int>(MWInput::A_QuickKeysMenu) },

                { "ToggleHUD", static_cast<int>(MWInput::A_ToggleHUD) },
                { "ToggleDebug", static_cast<int>(MWInput::A_ToggleDebug) },
                { "TogglePostProcessorHUD", static_cast<int>(MWInput::A_TogglePostProcessorHUD) },

                { "ZoomIn", static_cast<int>(MWInput::A_ZoomIn) },
                { "ZoomOut", static_cast<int>(MWInput::A_ZoomOut) },
            });

        // input.CONTROL_SWITCH is deprecated, remove after releasing 0.49
        lua_newtable(lua);
        lua_pushliteral(lua, "playercontrols");
        lua_setfield(lua, -2, "Controls");
        lua_pushliteral(lua, "playerfighting");
        lua_setfield(lua, -2, "Fighting");
        lua_pushliteral(lua, "playerjumping");
        lua_setfield(lua, -2, "Jumping");
        lua_pushliteral(lua, "playerlooking");
        lua_setfield(lua, -2, "Looking");
        lua_pushliteral(lua, "playermagic");
        lua_setfield(lua, -2, "Magic");
        lua_pushliteral(lua, "playerviewswitch");
        lua_setfield(lua, -2, "ViewMode");
        lua_pushliteral(lua, "vanitymode");
        lua_setfield(lua, -2, "VanityMode");
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "CONTROL_SWITCH");

        Native::constants(lua, "CONTROLLER_BUTTON",
            {
                { "A", static_cast<int>(SDL_CONTROLLER_BUTTON_A) },
                { "B", static_cast<int>(SDL_CONTROLLER_BUTTON_B) },
                { "X", static_cast<int>(SDL_CONTROLLER_BUTTON_X) },
                { "Y", static_cast<int>(SDL_CONTROLLER_BUTTON_Y) },
                { "Back", static_cast<int>(SDL_CONTROLLER_BUTTON_BACK) },
                { "Guide", static_cast<int>(SDL_CONTROLLER_BUTTON_GUIDE) },
                { "Start", static_cast<int>(SDL_CONTROLLER_BUTTON_START) },
                { "LeftStick", static_cast<int>(SDL_CONTROLLER_BUTTON_LEFTSTICK) },
                { "RightStick", static_cast<int>(SDL_CONTROLLER_BUTTON_RIGHTSTICK) },
                { "LeftShoulder", static_cast<int>(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) },
                { "RightShoulder", static_cast<int>(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) },
                { "DPadUp", static_cast<int>(SDL_CONTROLLER_BUTTON_DPAD_UP) },
                { "DPadDown", static_cast<int>(SDL_CONTROLLER_BUTTON_DPAD_DOWN) },
                { "DPadLeft", static_cast<int>(SDL_CONTROLLER_BUTTON_DPAD_LEFT) },
                { "DPadRight", static_cast<int>(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) },
                { "Misc1", static_cast<int>(SDL_CONTROLLER_BUTTON_MISC1) },
                { "Paddle1", static_cast<int>(SDL_CONTROLLER_BUTTON_PADDLE1) },
                { "Paddle2", static_cast<int>(SDL_CONTROLLER_BUTTON_PADDLE2) },
                { "Paddle3", static_cast<int>(SDL_CONTROLLER_BUTTON_PADDLE3) },
                { "Paddle4", static_cast<int>(SDL_CONTROLLER_BUTTON_PADDLE4) },
                { "Touchpad", static_cast<int>(SDL_CONTROLLER_BUTTON_TOUCHPAD) },
                { "Max", static_cast<int>(SDL_CONTROLLER_BUTTON_MAX) },
            });

        Native::constants(lua, "CONTROLLER_AXIS",
            {
                { "LeftX", static_cast<int>(SDL_CONTROLLER_AXIS_LEFTX) },
                { "LeftY", static_cast<int>(SDL_CONTROLLER_AXIS_LEFTY) },
                { "RightX", static_cast<int>(SDL_CONTROLLER_AXIS_RIGHTX) },
                { "RightY", static_cast<int>(SDL_CONTROLLER_AXIS_RIGHTY) },
                { "TriggerLeft", static_cast<int>(SDL_CONTROLLER_AXIS_TRIGGERLEFT) },
                { "TriggerRight", static_cast<int>(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) },

                { "LookUpDown", static_cast<int>(SDL_CONTROLLER_AXIS_MAX) + static_cast<int>(MWInput::A_LookUpDown) },
                { "LookLeftRight",
                    static_cast<int>(SDL_CONTROLLER_AXIS_MAX) + static_cast<int>(MWInput::A_LookLeftRight) },
                { "MoveForwardBackward",
                    static_cast<int>(SDL_CONTROLLER_AXIS_MAX) + static_cast<int>(MWInput::A_MoveForwardBackward) },
                { "MoveLeftRight",
                    static_cast<int>(SDL_CONTROLLER_AXIS_MAX) + static_cast<int>(MWInput::A_MoveLeftRight) },
            });

        Native::constants(lua, "KEY",
            {
                { "_0", static_cast<int>(SDL_SCANCODE_0) },
                { "_1", static_cast<int>(SDL_SCANCODE_1) },
                { "_2", static_cast<int>(SDL_SCANCODE_2) },
                { "_3", static_cast<int>(SDL_SCANCODE_3) },
                { "_4", static_cast<int>(SDL_SCANCODE_4) },
                { "_5", static_cast<int>(SDL_SCANCODE_5) },
                { "_6", static_cast<int>(SDL_SCANCODE_6) },
                { "_7", static_cast<int>(SDL_SCANCODE_7) },
                { "_8", static_cast<int>(SDL_SCANCODE_8) },
                { "_9", static_cast<int>(SDL_SCANCODE_9) },

                { "NP_0", static_cast<int>(SDL_SCANCODE_KP_0) },
                { "NP_1", static_cast<int>(SDL_SCANCODE_KP_1) },
                { "NP_2", static_cast<int>(SDL_SCANCODE_KP_2) },
                { "NP_3", static_cast<int>(SDL_SCANCODE_KP_3) },
                { "NP_4", static_cast<int>(SDL_SCANCODE_KP_4) },
                { "NP_5", static_cast<int>(SDL_SCANCODE_KP_5) },
                { "NP_6", static_cast<int>(SDL_SCANCODE_KP_6) },
                { "NP_7", static_cast<int>(SDL_SCANCODE_KP_7) },
                { "NP_8", static_cast<int>(SDL_SCANCODE_KP_8) },
                { "NP_9", static_cast<int>(SDL_SCANCODE_KP_9) },
                { "NP_Divide", static_cast<int>(SDL_SCANCODE_KP_DIVIDE) },
                { "NP_Enter", static_cast<int>(SDL_SCANCODE_KP_ENTER) },
                { "NP_Minus", static_cast<int>(SDL_SCANCODE_KP_MINUS) },
                { "NP_Multiply", static_cast<int>(SDL_SCANCODE_KP_MULTIPLY) },
                { "NP_Delete", static_cast<int>(SDL_SCANCODE_KP_PERIOD) },
                { "NP_Plus", static_cast<int>(SDL_SCANCODE_KP_PLUS) },

                { "F1", static_cast<int>(SDL_SCANCODE_F1) },
                { "F2", static_cast<int>(SDL_SCANCODE_F2) },
                { "F3", static_cast<int>(SDL_SCANCODE_F3) },
                { "F4", static_cast<int>(SDL_SCANCODE_F4) },
                { "F5", static_cast<int>(SDL_SCANCODE_F5) },
                { "F6", static_cast<int>(SDL_SCANCODE_F6) },
                { "F7", static_cast<int>(SDL_SCANCODE_F7) },
                { "F8", static_cast<int>(SDL_SCANCODE_F8) },
                { "F9", static_cast<int>(SDL_SCANCODE_F9) },
                { "F10", static_cast<int>(SDL_SCANCODE_F10) },
                { "F11", static_cast<int>(SDL_SCANCODE_F11) },
                { "F12", static_cast<int>(SDL_SCANCODE_F12) },

                { "A", static_cast<int>(SDL_SCANCODE_A) },
                { "B", static_cast<int>(SDL_SCANCODE_B) },
                { "C", static_cast<int>(SDL_SCANCODE_C) },
                { "D", static_cast<int>(SDL_SCANCODE_D) },
                { "E", static_cast<int>(SDL_SCANCODE_E) },
                { "F", static_cast<int>(SDL_SCANCODE_F) },
                { "G", static_cast<int>(SDL_SCANCODE_G) },
                { "H", static_cast<int>(SDL_SCANCODE_H) },
                { "I", static_cast<int>(SDL_SCANCODE_I) },
                { "J", static_cast<int>(SDL_SCANCODE_J) },
                { "K", static_cast<int>(SDL_SCANCODE_K) },
                { "L", static_cast<int>(SDL_SCANCODE_L) },
                { "M", static_cast<int>(SDL_SCANCODE_M) },
                { "N", static_cast<int>(SDL_SCANCODE_N) },
                { "O", static_cast<int>(SDL_SCANCODE_O) },
                { "P", static_cast<int>(SDL_SCANCODE_P) },
                { "Q", static_cast<int>(SDL_SCANCODE_Q) },
                { "R", static_cast<int>(SDL_SCANCODE_R) },
                { "S", static_cast<int>(SDL_SCANCODE_S) },
                { "T", static_cast<int>(SDL_SCANCODE_T) },
                { "U", static_cast<int>(SDL_SCANCODE_U) },
                { "V", static_cast<int>(SDL_SCANCODE_V) },
                { "W", static_cast<int>(SDL_SCANCODE_W) },
                { "X", static_cast<int>(SDL_SCANCODE_X) },
                { "Y", static_cast<int>(SDL_SCANCODE_Y) },
                { "Z", static_cast<int>(SDL_SCANCODE_Z) },

                { "LeftArrow", static_cast<int>(SDL_SCANCODE_LEFT) },
                { "RightArrow", static_cast<int>(SDL_SCANCODE_RIGHT) },
                { "UpArrow", static_cast<int>(SDL_SCANCODE_UP) },
                { "DownArrow", static_cast<int>(SDL_SCANCODE_DOWN) },

                { "LeftAlt", static_cast<int>(SDL_SCANCODE_LALT) },
                { "LeftCtrl", static_cast<int>(SDL_SCANCODE_LCTRL) },
                { "LeftBracket", static_cast<int>(SDL_SCANCODE_LEFTBRACKET) },
                { "LeftSuper", static_cast<int>(SDL_SCANCODE_LGUI) },
                { "LeftShift", static_cast<int>(SDL_SCANCODE_LSHIFT) },
                { "RightAlt", static_cast<int>(SDL_SCANCODE_RALT) },
                { "RightCtrl", static_cast<int>(SDL_SCANCODE_RCTRL) },
                { "RightSuper", static_cast<int>(SDL_SCANCODE_RGUI) },
                { "RightBracket", static_cast<int>(SDL_SCANCODE_RIGHTBRACKET) },
                { "RightShift", static_cast<int>(SDL_SCANCODE_RSHIFT) },

                { "Apostrophe", static_cast<int>(SDL_SCANCODE_APOSTROPHE) },
                { "BackSlash", static_cast<int>(SDL_SCANCODE_BACKSLASH) },
                { "Backspace", static_cast<int>(SDL_SCANCODE_BACKSPACE) },
                { "CapsLock", static_cast<int>(SDL_SCANCODE_CAPSLOCK) },
                { "Comma", static_cast<int>(SDL_SCANCODE_COMMA) },
                { "Delete", static_cast<int>(SDL_SCANCODE_DELETE) },
                { "End", static_cast<int>(SDL_SCANCODE_END) },
                { "Enter", static_cast<int>(SDL_SCANCODE_RETURN) },
                { "Equals", static_cast<int>(SDL_SCANCODE_EQUALS) },
                { "Escape", static_cast<int>(SDL_SCANCODE_ESCAPE) },
                { "Home", static_cast<int>(SDL_SCANCODE_HOME) },
                { "Insert", static_cast<int>(SDL_SCANCODE_INSERT) },
                { "Minus", static_cast<int>(SDL_SCANCODE_MINUS) },
                { "NumLock", static_cast<int>(SDL_SCANCODE_NUMLOCKCLEAR) },
                { "PageDown", static_cast<int>(SDL_SCANCODE_PAGEDOWN) },
                { "PageUp", static_cast<int>(SDL_SCANCODE_PAGEUP) },
                { "Period", static_cast<int>(SDL_SCANCODE_PERIOD) },
                { "Pause", static_cast<int>(SDL_SCANCODE_PAUSE) },
                { "PrintScreen", static_cast<int>(SDL_SCANCODE_PRINTSCREEN) },
                { "ScrollLock", static_cast<int>(SDL_SCANCODE_SCROLLLOCK) },
                { "Semicolon", static_cast<int>(SDL_SCANCODE_SEMICOLON) },
                { "Slash", static_cast<int>(SDL_SCANCODE_SLASH) },
                { "Space", static_cast<int>(SDL_SCANCODE_SPACE) },
                { "Tab", static_cast<int>(SDL_SCANCODE_TAB) },
            });

        LuaUtil::wrapReadOnly(lua);
        lua_pushvalue(lua, -1);
        lua_rawseti(lua, -3, key);
        lua_remove(lua, -2);
    }
}
