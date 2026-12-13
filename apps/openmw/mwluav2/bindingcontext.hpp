#ifndef OPENMW_MWLUAV2_BINDINGCONTEXT_HPP
#define OPENMW_MWLUAV2_BINDINGCONTEXT_HPP

#include <array>
#include <map>
#include <memory>
#include <vector>

#include <components/lua/callback.hpp>

#include "../mwbase/inputmanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "classes/ui.hpp"
#include "datatypes/signal.hpp"

namespace LuaV2
{
    inline constexpr char screenType[] = "LuaV2.UI.Screen";
    struct SettingWatch
    {
        std::shared_ptr<Signal> mSignal;
        SettingValue mLastValue;
    };

    struct BindingContext
    {
        BindingContext(lua_State* lua, int hiddenData, bool menu, SettingsStore& settings);

        void close();
        bool valid(lua_State* lua) const;
        std::shared_ptr<Signal> watchSetting(std::size_t index);
        void dispatchSettingChanges(lua_State* lua);
        void cancelRebind();
        void dispatchBindingChanges(lua_State* lua);

        LuaUtil::Binding::RegistryRef mHiddenData;
        const bool mMenu;
        SettingsStore& mSettings;
        std::map<std::size_t, SettingWatch> mSettingWatches;
        std::shared_ptr<Signal> mPreRender = std::make_shared<Signal>();
        std::shared_ptr<Signal> mStateChanged;
        std::shared_ptr<Signal> mCharactersReady;
        std::shared_ptr<Signal> mCharacterRejected;
        std::shared_ptr<Signal> mConnected;
        std::shared_ptr<Signal> mConnectionFailed;
        std::shared_ptr<Signal> mDisconnected;
        std::shared_ptr<Signal> mOptionsRequested;
        std::shared_ptr<Signal> mLoadRequested;
        std::shared_ptr<Signal> mSaveRequested;
        std::shared_ptr<Signal> mSaveCompleted;
        std::shared_ptr<MWBase::StateManager::SaveResult> mSaveResult;
        std::shared_ptr<Signal> mBindingChanged;
        std::shared_ptr<Signal> mRebindSignal;
        std::shared_ptr<MWBase::RebindResult> mRebindResult;
        std::map<std::pair<int, bool>, std::optional<MWBase::ActionBinding>> mBindings;
        std::size_t mBindingRevision = 0;
        int mRebindSerial = 0;
        std::array<std::shared_ptr<Signal>, static_cast<std::size_t>(InputSignal::Count)> mInputSignals;
        bool mMenuOverlayOpen = false;
    };

    template <class T>
    T& handle(lua_State* lua, int index, const char* type)
    {
        if (auto* value = LuaUtil::Binding::testUserdata(lua, index, type))
            return *static_cast<T*>(value);
        throw std::runtime_error(std::format("Expected {}", type));
    }

    void beginMetatable(lua_State* lua, const char* name);
    BindingContext& getBindingContext(UiRuntime::Screen& screen);
}

#endif
