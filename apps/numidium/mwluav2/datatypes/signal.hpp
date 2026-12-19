#ifndef NUMIDIUM_MWLUAV2_DATATYPES_SIGNAL_HPP
#define NUMIDIUM_MWLUAV2_DATATYPES_SIGNAL_HPP

#include <memory>
#include <variant>
#include <vector>

#include <components/lua/binding.hpp>

#include "../../mwbase/inputmanager.hpp"
#include "../classes/ui.hpp"
#include "../classes/services/userinput.hpp"

namespace LuaV2
{
    void registerSignalBindings(lua_State* lua);
    using WidgetConnections = std::vector<std::weak_ptr<LuaUtil::Binding::RegistryRef>>;
    WidgetConnections& widgetConnections(lua_State* lua, int index, const std::shared_ptr<UiRuntime::Screen>& screen);

    inline constexpr char signalType[] = "LuaV2.UI.Signal";

    struct WidgetEvent
    {
        InputEvent mInput;
        std::optional<InputCoordinates> mCoordinates;
        std::string_view mKind;
    };

    struct SettingChange
    {
        SettingValue mValue;
        SettingValue mPrevious;
    };

    struct BindingChange
    {
        std::string_view mAction;
        bool mKeyboard;
    };

    using EventArgument = std::variant<std::monostate, double, std::string, const InputEvent*, const UserInput*, PreferredInput,
        WidgetEvent, SettingChange, BindingChange, MWBase::RebindResult>;

    struct Signal
    {
        void emit(lua_State* lua, const EventArgument& argument = {});
        void close();
        bool connected() const;

        std::vector<std::shared_ptr<LuaUtil::Binding::RegistryRef>> mListeners;
        bool mClosed = false;
    };

    struct SignalHandle
    {
        std::weak_ptr<UiRuntime::Screen> mScreen;
        std::shared_ptr<Signal> mSignal;
    };
}

#endif
