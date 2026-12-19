#ifndef MWLUA_LOCALSCRIPTS_H
#define MWLUA_LOCALSCRIPTS_H

#include <string_view>
#include <utility>

#include <components/lua/luastate.hpp>
#include <components/lua/scriptscontainer.hpp>

#include "../mwbase/luamanager.hpp"
#include "../mwmechanics/actorutil.hpp"

#include "object.hpp"

namespace MWLua
{
    struct Context;
    class LocalScripts;
    class LuaManager;

    namespace Native
    {
        struct Value;
    }

    using CachedLuaValue = std::shared_ptr<const LuaUtil::Binding::RegistryRef>;

    struct StatValue
    {
        std::variant<std::monostate, double, std::string, CachedLuaValue> mValue;

        StatValue() = default;
        StatValue(double value)
            : mValue(value)
        {
        }
        StatValue(std::string value)
            : mValue(std::move(value))
        {
        }
        StatValue(CachedLuaValue value)
            : mValue(std::move(value))
        {
        }

        double number() const;
    };

    void pushNativeValue(lua_State* lua, const StatValue& value);

    struct SelfObject : public LObject
    {
        class CachedStat
        {
        public:
            using Index = std::variant<int, ESM::RefId, std::monostate>;
            using Setter = void (*)(const Index&, std::string_view, const MWWorld::Ptr&, const Native::Value&);

            CachedStat(Setter setter, Index index, std::string_view prop)
                : mSetter(setter)
                , mIndex(std::move(index))
                , mProp(std::move(prop))
            {
            }

            void operator()(const MWWorld::Ptr& ptr, const Native::Value& object) const
            {
                mSetter(mIndex, mProp, ptr, object);
            }

            bool operator<(const CachedStat& other) const
            {
                return std::tie(mSetter, mIndex, mProp) < std::tie(other.mSetter, other.mIndex, other.mProp);
            }

        private:
            Setter mSetter; // Function that updates a stat's property
            Index mIndex; // Optional index to disambiguate the stat
            std::string_view mProp; // Name of the stat's property
        };

        SelfObject(const LObject& obj)
            : LObject(obj)
            , mIsActive(false)
        {
        }

        const CachedLuaValue* getCachedStat(const CachedStat& key) const
        {
            auto it = mStatsCache.find(key);
            if (it != mStatsCache.end())
                return &it->second;
            return nullptr;
        }
        void cacheStat(LuaManager&, CachedStat, const Native::Value&);
        bool isSelfObject() const override { return true; }

        MWBase::LuaManager::ActorControls mControls;
        bool mIsActive;
        bool mMovementOverride = false;
        bool mCombatOverride = false;
        bool mUiOverride = false;

    private:
        friend class LocalScripts;
        std::map<CachedStat, CachedLuaValue> mStatsCache;
    };

    std::shared_ptr<SelfObject*> readSelfHandle(lua_State* lua, int index);

    class LocalScripts : public LuaUtil::ScriptsContainer
    {
    public:
        static void initializeSelfPackage(const Context&);
        LocalScripts(LuaUtil::LuaState* lua, const LObject& obj, LuaUtil::ScriptTracker* tracker = nullptr);
        ~LocalScripts() override;

        MWBase::LuaManager::ActorControls* getActorControls() { return &mData.mControls; }
        bool combatOverridden() const { return mData.mCombatOverride; }
        bool uiOverridden() const { return mData.mUiOverride; }
        bool movementOverridden() const { return mData.mMovementOverride; }
        const MWWorld::Ptr& getPtrOrEmpty() const { return mData.ptrOrEmpty(); }

        void setActive(bool active, bool callHandlers = true);
        bool isActive() const override { return mData.mIsActive; }
        void onConsume(const LObject& consumable) { callEngineHandlers(mOnConsumeHandlers, consumable); }
        void onActivated(const LObject& actor) { callEngineHandlers(mOnActivatedHandlers, actor); }
        void onTeleported() { callEngineHandlers(mOnTeleportedHandlers); }
        void onAnimationTextKey(std::string_view groupname, std::string_view key)
        {
            callEngineHandlers(mOnAnimationTextKeyHandlers, groupname, key);
        }
        void onPlayAnimation(std::string_view groupname, const LuaUtil::Binding::RegistryRef& options)
        {
            callEngineHandlersWith(mOnPlayAnimationHandlers, [&](lua_State* lua) {
                LuaUtil::Binding::pushString(lua, groupname);
                options.push(lua);
                return 2;
            });
        }
        void onAnimationEnded(std::string_view groupname, std::string_view startKey, std::string_view stopKey,
            float time, float completion)
        {
            callEngineHandlers(mOnAnimationEndedHandlers, groupname, startKey, stopKey, time, completion);
        }
        void onSkillUse(std::string_view skillId, int useType, float scale)
        {
            callEngineHandlers(mOnSkillUse, skillId, useType, scale);
        }
        void onSkillLevelUp(std::string_view skillId, std::string_view source)
        {
            callEngineHandlers(mOnSkillLevelUp, skillId, source);
        }
        void onJailTimeServed(int days) { callEngineHandlers(mOnJailTimeServed, days); }

        void applyStatsCache();

        // Calls a lua interface on the player's scripts. This call is only meant for use in updating UI elements.
        template <typename T, typename... Args>
        static std::optional<T> callPlayerInterface(
            std::string_view interfaceName, std::string_view identifier, const Args&... args)
        {
            auto player = MWMechanics::getPlayer();
            auto scripts = player.getRefData().getLuaScripts();
            if (scripts)
                return scripts->callInterface<T>(interfaceName, identifier, args...);

            return std::nullopt;
        }

    protected:
        SelfObject mData;

    private:
        std::shared_ptr<SelfObject*> mSelf;
        EngineHandlerList mOnActiveHandlers{ "onActive" };
        EngineHandlerList mOnInactiveHandlers{ "onInactive" };
        EngineHandlerList mOnConsumeHandlers{ "onConsume" };
        EngineHandlerList mOnActivatedHandlers{ "onActivated" };
        EngineHandlerList mOnTeleportedHandlers{ "onTeleported" };
        EngineHandlerList mOnAnimationTextKeyHandlers{ "_onAnimationTextKey" };
        EngineHandlerList mOnPlayAnimationHandlers{ "_onPlayAnimation" };
        EngineHandlerList mOnAnimationEndedHandlers{ "_onAnimationEnded" };
        EngineHandlerList mOnSkillUse{ "_onSkillUse" };
        EngineHandlerList mOnSkillLevelUp{ "_onSkillLevelUp" };
        EngineHandlerList mOnJailTimeServed{ "_onJailTimeServed" };
    };

}

#endif // MWLUA_LOCALSCRIPTS_H
