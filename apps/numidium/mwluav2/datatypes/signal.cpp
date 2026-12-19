#include "signal.hpp"

#include "../bindingcontext.hpp"
#include "../enums/enums.hpp"
#include "../classes/services/userinputservice.hpp"

#include <components/luav2/call.hpp>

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
        int describeCallbackError(lua_State* lua)
        {
            // Native binding exceptions arrive without the source location of the Luau call.
            lua_Debug frame{};
            for (int level = 1; lua_getinfo(lua, level, "sl", &frame); ++level)
            {
                if (frame.currentline <= 0)
                    continue;

                const char* message = lua_tostring(lua, 1);
                lua_pushfstring(lua, "%s (at %s:%d)", message ? message : "UI callback failed", frame.short_src,
                    frame.currentline);
                break;
            }
            return 1;
        }

        int connect(lua_State* lua)
        {
            auto& signal = handle<SignalHandle>(lua, 1, signalType);
            auto screen = signal.mScreen.lock();
            if (!screen || signal.mSignal->mClosed)
                throw std::runtime_error("UI signal is closed");
            auto* connections = lua_isnoneornil(lua, 3) ? nullptr : &widgetConnections(lua, 3, screen);
            luaL_checktype(lua, 2, LUA_TFUNCTION);
            auto& listeners = signal.mSignal->mListeners;
            std::erase_if(listeners, [](const auto& listener) { return !*listener; });
            if (listeners.size() >= 256)
                throw std::runtime_error("UI listener limit reached");
            auto listener = std::make_shared<RegistryRef>(lua, 2);
            listeners.push_back(listener);
            if (connections)
            {
                std::erase_if(*connections, [](const auto& entry) { return entry.expired(); });
                connections->push_back(listener);
            }
            pushUserdata(lua, connectionType, std::weak_ptr<RegistryRef>(listener));
            return 1;
        }

        int disconnect(lua_State* lua)
        {
            if (auto listener = handle<std::weak_ptr<RegistryRef>>(lua, 1, connectionType).lock())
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
            if (!*listener)
                continue;
            try
            {
                // The function on the stack remains valid if it disconnects itself.
                runProtected(lua, [&](lua_State* state) {
                    pushFunction<describeCallbackError>(state);
                    const int errorHandler = lua_gettop(state);
                    listener->push(state);
                    int count = 1;
                    if (const auto* number = std::get_if<double>(&argument))
                        lua_pushnumber(state, *number);
                    else if (const auto* text = std::get_if<std::string>(&argument))
                        pushString(state, *text);
                    else if (const auto* event = std::get_if<const InputEvent*>(&argument))
                        pushInputEvent(state, **event);
                    else if (const auto* input = std::get_if<const UserInput*>(&argument))
                        count = pushLastDevice(state, **input);
                    else if (const auto* preferred = std::get_if<PreferredInput>(&argument))
                        pushPreferredInput(state, *preferred);
                    else if (const auto* widget = std::get_if<WidgetEvent>(&argument))
                        pushInputEvent(state, widget->mInput, widget->mCoordinates, widget->mKind);
                    else if (const auto* change = std::get_if<SettingChange>(&argument))
                    {
                        pushSettingValue(state, change->mValue);
                        pushSettingValue(state, change->mPrevious);
                        count = 2;
                    }
                    else if (const auto* binding = std::get_if<BindingChange>(&argument))
                    {
                        pushString(state, binding->mAction);
                        lua_pushstring(state, binding->mKeyboard ? "KeyboardMouse" : "Controller");
                        count = 2;
                    }
                    else if (const auto* result = std::get_if<MWBase::RebindResult>(&argument))
                        lua_pushstring(state, *result == MWBase::RebindResult::Applied ? "Applied" : "Cancelled");
                    else
                        count = 0;
                    if (lua_pcall(state, count, 0, errorHandler) != LUA_OK)
                        lua_error(state);
                });
            }
            catch (const std::exception& e)
            {
                *listener = {};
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
