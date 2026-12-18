#include "bindingcontext.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    BindingContext::BindingContext(bool application, SettingsStore& settings)
        : mApplication(application)
        , mSettings(settings)
        , mStateChanged(application ? std::make_shared<Signal>() : nullptr)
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
        if (mApplication)
        {
            mServices = {};
            for (const auto& signal : { mContentLoaded, mEngineReady, mWorldEntered, mWorldLeft,
                     mLoadingStarted, mProgressChanged, mLoadingFrame, mLoadingFinished, mWorldPrepared,
                     mPlayerDeathFinished, mNativeCloseBlocked })
                if (signal)
                    signal->close();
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
            if (mSaveCompleted)
                mSaveCompleted->close();
        }
    }

    void beginMetatable(lua_State* lua, const char* name)
    {
        luaL_newmetatable(lua, name);
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
    }
}
