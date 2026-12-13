#include "signal.hpp"

#include "../bindingcontext.hpp"
#include "../classes/services/userinputservice.hpp"

#include <algorithm>
#include <components/debug/debuglog.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char connectionType[] = "LuaV2.UI.Connection";
        int connect(lua_State* lua);
        int disconnect(lua_State* lua);
    }

    void registerSignalBindings(lua_State* lua)
    {
        beginMetatable(lua, signalType);
        lua_newtable(lua);
        setFunction<connect>(lua, "Connect");
        lua_setfield(lua, -2, "__index");
        lua_pop(lua, 1);
        beginMetatable(lua, connectionType);
        lua_newtable(lua);
        setFunction<disconnect>(lua, "Disconnect");
        lua_setfield(lua, -2, "__index");
        lua_pop(lua, 1);
    }

    namespace
    {
        int connect(lua_State* lua)
        {
            auto& signal = handle<SignalHandle>(lua, 1, signalType);
            auto screen = signal.mScreen.lock();
            if (!screen || signal.mSignal->mClosed)
                throw std::runtime_error("UI signal is closed");
            auto* connections = lua_isnoneornil(lua, 3) ? nullptr : &widgetConnections(lua, 3, screen);
            getBindingContext(*screen).mHiddenData.push(lua);
            auto listener = std::make_shared<LuaUtil::Callback>(LuaUtil::Callback::capture(lua, 2, -1));
            lua_pop(lua, 1);
            signal.mSignal->mListeners.push_back(listener);
            if (connections)
            {
                std::erase_if(*connections, [](const auto& entry) { return entry.expired(); });
                connections->push_back(listener);
            }
            pushUserdata(lua, connectionType, std::weak_ptr<LuaUtil::Callback>(listener));
            return 1;
        }

        int disconnect(lua_State* lua)
        {
            if (auto listener = handle<std::weak_ptr<LuaUtil::Callback>>(lua, 1, connectionType).lock())
                *listener = {};
            return 0;
        }
    }

    void Signal::emit(lua_State* lua, const EventArgument& argument)
    {
        if (mListeners.empty())
            return;
        std::erase_if(mListeners, [](const auto& listener) { return !listener->state(); });
        const auto listeners = mListeners;
        for (const auto& listener : listeners)
        {
            StackGuard guard(lua);
            try
            {
                // A callback can disconnect itself, another listener, or all listeners.
                const auto callback = *listener;
                if (!callback.state())
                    continue;
                int count = 1;
                if (const auto* number = std::get_if<double>(&argument))
                    lua_pushnumber(lua, *number);
                else if (const auto* text = std::get_if<std::string>(&argument))
                    pushString(lua, *text);
                else if (const auto* event = std::get_if<const InputEvent*>(&argument))
                    pushInputEvent(lua, **event);
                else if (const auto* input = std::get_if<const UserInput*>(&argument))
                    count = pushLastDevice(lua, **input);
                else if (const auto* widget = std::get_if<WidgetEvent>(&argument))
                    pushInputEvent(lua, widget->mInput, widget->mCoordinates, widget->mKind);
                else if (const auto* change = std::get_if<SettingChange>(&argument))
                {
                    pushSettingValue(lua, change->mValue);
                    pushSettingValue(lua, change->mPrevious);
                    count = 2;
                }
                else if (const auto* binding = std::get_if<BindingChange>(&argument))
                {
                    pushString(lua, binding->mAction);
                    lua_pushstring(lua, binding->mKeyboard ? "KeyboardMouse" : "Controller");
                    count = 2;
                }
                else if (const auto* result = std::get_if<MWBase::RebindResult>(&argument))
                    lua_pushstring(lua, *result == MWBase::RebindResult::Applied ? "Applied" : "Cancelled");
                else
                    count = 0;
                callback.invoke(lua, count);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Lua API v2 UI callback: " << e.what();
            }
        }
    }

    void Signal::close()
    {
        mClosed = true;
        for (const auto& listener : mListeners)
            *listener = {};
        mListeners.clear();
    }

    bool Signal::connected() const
    {
        return std::any_of(
            mListeners.begin(), mListeners.end(), [](const auto& listener) { return listener->state() != nullptr; });
    }
}
