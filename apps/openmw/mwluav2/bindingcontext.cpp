#include "bindingcontext.hpp"

#include <components/lua/scriptscontainer.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    BindingContext::BindingContext(lua_State* lua, int hiddenData, bool menu, SettingsStore& settings)
        : mHiddenData(lua, hiddenData)
        , mMenu(menu)
        , mSettings(settings)
        , mStateChanged(menu ? std::make_shared<Signal>() : nullptr)
    {
    }

    void BindingContext::close()
    {
        cancelRebind();
        if (mRebindSignal)
            mRebindSignal->close();
        if (mBindingChanged)
            mBindingChanged->close();
        mPreRender->close();
        for (const auto& signal : mInputSignals)
            if (signal)
                signal->close();
        for (const auto& [index, watch] : mSettingWatches)
            watch.mSignal->close();
        mSettingWatches.clear();
        if (mMenu)
        {
            mStateChanged->close();
            if (mCharactersReady)
                mCharactersReady->close();
            if (mCharacterRejected)
                mCharacterRejected->close();
            if (mConnected)
                mConnected->close();
            if (mConnectionFailed)
                mConnectionFailed->close();
            if (mDisconnected)
                mDisconnected->close();
            if (mOptionsRequested)
                mOptionsRequested->close();
            if (mLoadRequested)
                mLoadRequested->close();
            if (mSaveRequested)
                mSaveRequested->close();
            if (mSaveCompleted)
                mSaveCompleted->close();
        }
    }

    bool BindingContext::valid(lua_State* lua) const
    {
        StackGuard guard(lua);
        mHiddenData.push(lua);
        return LuaUtil::readScriptId(lua, -1).has_value();
    }

    void beginMetatable(lua_State* lua, const char* name)
    {
        luaL_newmetatable(lua, name);
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
    }
}
