#include "localscripts.hpp"

#include "nativefunction.hpp"

#include <components/misc/convert.hpp>

#include <glm/vec3.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwmechanics/aicombat.hpp"
#include "../mwmechanics/aiescort.hpp"
#include "../mwmechanics/aifollow.hpp"
#include "../mwmechanics/aipackage.hpp"
#include "../mwmechanics/aipursue.hpp"
#include "../mwmechanics/aisequence.hpp"
#include "../mwmechanics/aitravel.hpp"
#include "../mwmechanics/aiwander.hpp"
#include "../mwmechanics/attacktype.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"
#include "objectbindings.hpp"

#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>

template <>
inline constexpr bool MWLua::Native::isUserdata<std::shared_ptr<MWMechanics::AiPackage>> = true;

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Controls = MWBase::LuaManager::ActorControls;
        constexpr char controlsType[] = "Numidium.ActorControls";
        constexpr std::pair<std::string_view, float Controls::*> movementControls[]
            = { { "movement", &Controls::mMovement }, { "sideMovement", &Controls::mSideMovement },
                  { "pitchChange", &Controls::mPitchChange }, { "yawChange", &Controls::mYawChange } };
        constexpr std::pair<std::string_view, bool Controls::*> toggleControls[]
            = { { "run", &Controls::mRun }, { "sneak", &Controls::mSneak }, { "jump", &Controls::mJump } };

        SelfObject& controlOwner(lua_State* lua)
        {
            auto* self = **static_cast<const std::shared_ptr<SelfObject*>*>(luaL_checkudata(lua, 1, controlsType));
            if (!self)
                throw std::runtime_error("Actor controls are no longer available");
            return *self;
        }

        void registerControls(lua_State* lua)
        {
            luaL_newmetatable(lua, controlsType);
            setFunction<+[](lua_State* state) -> int {
                const auto& owner = controlOwner(state);
                const auto& controls = owner.mControls;
                const auto key = checkString(state, 2);
                for (const auto& [name, member] : movementControls)
                {
                    if (name == key)
                    {
                        lua_pushnumber(state, controls.*member);
                        return 1;
                    }
                }
                for (const auto& [name, member] : toggleControls)
                {
                    if (name == key)
                    {
                        lua_pushboolean(state, controls.*member);
                        return 1;
                    }
                }
                if (key == "use")
                    lua_pushinteger(state, static_cast<int>(controls.mUse));
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& owner = controlOwner(state);
                auto& controls = owner.mControls;
                const auto key = checkString(state, 2);
                for (const auto& [name, member] : movementControls)
                {
                    if (name == key)
                    {
                        controls.*member = static_cast<float>(checkNumber(state, 3));
                        controls.mChanged = true;
                        return 0;
                    }
                }
                for (const auto& [name, member] : toggleControls)
                {
                    if (name == key)
                    {
                        controls.*member = checkBoolean(state, 3);
                        controls.mChanged = true;
                        return 0;
                    }
                }
                if (key == "_combatOverride" || key == "_uiOverride")
                {
                    auto& flag = key == "_combatOverride" ? owner.mCombatOverride : owner.mUiOverride;
                    flag = checkBoolean(state, 3);
                    return 0;
                }
                if (key == "_movementOverride")
                {
                    owner.mMovementOverride = checkBoolean(state, 3);
                    return 0;
                }
                if (key != "use")
                    throw std::runtime_error("Unknown actor control");
                controls.mUse = static_cast<MWMechanics::AttackType>(checkInteger(state, 3));
                controls.mChanged = true;
                return 0;
            }>(lua, "__newindex");
            lua_pop(lua, 1);
        }

        glm::vec3 checkPosition(lua_State* lua, int index)
        {
            const auto position = LuaUtil::readMathValue<glm::vec3>(lua, index);
            if (!position)
                throw std::runtime_error("Expected a vector position");
            return *position;
        }
    }

    void pushNativeValue(lua_State* lua, const StatValue& value)
    {
        std::visit(
            [lua](const auto& entry) {
                using T = std::decay_t<decltype(entry)>;
                if constexpr (std::is_same_v<T, std::monostate>)
                    lua_pushnil(lua);
                else if constexpr (std::is_same_v<T, CachedLuaValue>)
                    entry->push(lua);
                else
                    Native::push(lua, entry);
            },
            value.mValue);
    }

    double StatValue::number() const
    {
        if (const auto* value = std::get_if<double>(&mValue))
            return *value;
        if (const auto* ref = std::get_if<CachedLuaValue>(&mValue); ref && **ref)
        {
            lua_State* lua = (*ref)->state();
            LuaUtil::Binding::StackGuard stack(lua);
            (*ref)->push(lua);
            return LuaUtil::Binding::checkNumber(lua, -1);
        }
        throw std::runtime_error("Expected a numeric stat value");
    }

    void SelfObject::cacheStat(LuaManager& manager, SelfObject::CachedStat key, const Native::Value& value)
    {
        if (mStatsCache.empty())
        {
            manager.addAction(
                [obj = Object(*this)] {
                    LocalScripts* scripts = obj.ptr().getRefData().getLuaScripts();
                    if (scripts)
                        scripts->applyStatsCache();
                },
                "StatUpdateAction");
        }
        mStatsCache[std::move(key)] = std::make_shared<LuaUtil::Binding::RegistryRef>(value.lua, value.index);
    }

    namespace
    {
        struct AiIdle
        {
            std::shared_ptr<MWMechanics::AiPackage> mPackage;
        };

        void pushNativeValue(lua_State* lua, const AiIdle& idle)
        {
            if (idle.mPackage->getTypeId() == MWMechanics::AiPackageTypeId::Wander)
            {
                const auto& groups = static_cast<const MWMechanics::AiWander&>(*idle.mPackage).getIdle();
                if (!groups.empty())
                {
                    lua_createtable(lua, 0, static_cast<int>(groups.size()));
                    for (size_t i = 0; i < groups.size(); ++i)
                    {
                        LuaUtil::Binding::pushString(lua, MWMechanics::AiWander::getIdleGroupName(i));
                        lua_pushinteger(lua, groups[i]);
                        lua_rawset(lua, -3);
                    }
                    return;
                }
            }
            lua_pushnil(lua);
        }
    }

    void LocalScripts::initializeSelfPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        registerControls(lua);

        using AiPackage = MWMechanics::AiPackage;
        using Package = std::shared_ptr<AiPackage>;
        Native::Properties<Package> properties(lua);
        properties.add("type", [](const Package& p) -> std::string_view {
            switch (p->getTypeId())
            {
                case MWMechanics::AiPackageTypeId::Wander:
                    return "Wander";
                case MWMechanics::AiPackageTypeId::Travel:
                    return "Travel";
                case MWMechanics::AiPackageTypeId::Escort:
                    return "Escort";
                case MWMechanics::AiPackageTypeId::Follow:
                    return "Follow";
                case MWMechanics::AiPackageTypeId::Activate:
                    return "Activate";
                case MWMechanics::AiPackageTypeId::Combat:
                    return "Combat";
                case MWMechanics::AiPackageTypeId::Pursue:
                    return "Pursue";
                case MWMechanics::AiPackageTypeId::AvoidDoor:
                    return "AvoidDoor";
                case MWMechanics::AiPackageTypeId::Face:
                    return "Face";
                case MWMechanics::AiPackageTypeId::Breathe:
                    return "Breathe";
                case MWMechanics::AiPackageTypeId::Cast:
                    return "Cast";
                default:
                    return "Unknown";
            }
        });
        properties.add("target", [](const Package& p) -> std::optional<LObject> {
            MWWorld::Ptr target = p->getTarget();
            if (target.isEmpty())
                return std::nullopt;
            else
                return LObject(getId(target));
        });
        properties.add("sideWithTarget", [](const Package& p) { return p->sideWithTarget(); });
        properties.add("destPosition", [](const Package& p) { return Misc::Convert::toGlm(p->getDestination()); });
        properties.add("distance", [](const Package& p) { return p->getDistance(); });
        properties.add("duration", [](const Package& p) { return p->getDuration(); });
        properties.add("idle", [](const Package& p) { return AiIdle{ p }; });

        properties.add("isRepeat", [](const Package& p) { return p->getRepeat(); });

        properties.finish();

        using namespace LuaUtil::Binding;
        luaL_newmetatable(lua, selfObjectType);
        setFunction<+[](lua_State* state) -> int {
            pushString(state, "numidium.self[" + checkObjectOrCell<SelfObject>(state, 1).toString() + "]");
            return 1;
        }>(lua, "__tostring");

        lua_createtable(lua, 0, 12);
        const int methods = lua_gettop(lua);
        lua_createtable(lua, 0, 5);
        const auto setAttack = [lua](const char* name, MWMechanics::AttackType attack) {
            lua_pushinteger(lua, static_cast<int>(attack));
            lua_setfield(lua, -2, name);
        };
        setAttack("NoAttack", MWMechanics::AttackType::NoAttack);
        setAttack("Any", MWMechanics::AttackType::Any);
        setAttack("Chop", MWMechanics::AttackType::Chop);
        setAttack("Slash", MWMechanics::AttackType::Slash);
        setAttack("Thrust", MWMechanics::AttackType::Thrust);
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, methods, "ATTACK_TYPE");
        setFunction<+[](lua_State* state) -> int {
            lua_pushboolean(state, checkObjectOrCell<SelfObject>(state, 1).mIsActive);
            return 1;
        }>(lua, "isActive");
        setFunction<+[](lua_State* state) -> int {
            checkObjectOrCell<SelfObject>(state, 1).mControls.mDisableAI = !checkBoolean(state, 2);
            return 0;
        }>(lua, "enableAI");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            auto& ai = ptr.getClass().getCreatureStats(ptr).getAiSequence();
            lua_pushboolean(state, !ai.isEmpty() && ai.isFleeing());
            return 1;
        }>(lua, "_isFleeing");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            auto& ai = ptr.getClass().getCreatureStats(ptr).getAiSequence();
            if (ai.isEmpty())
                lua_pushnil(state);
            else
                Native::pushUsertype(state, *ai.begin());
            return 1;
        }>(lua, "_getActiveAiPackage");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            if (!lua_isfunction(state, 2))
                throw std::runtime_error("Expected an AI package filter function");
            auto& ai = ptr.getClass().getCreatureStats(ptr).getAiSequence();
            ai.erasePackagesIf([&](auto& package) {
                lua_pushvalue(state, 2);
                Native::pushUsertype(state, package);
                call(state, 1, 1);
                const bool erase = !lua_isnil(state, -1) && !checkBoolean(state, -1);
                lua_pop(state, 1);
                return erase;
            });
            return 0;
        }>(lua, "_iterateAndFilterAiSequence");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            const auto& target = checkObjectOrCell<LObject>(state, 2).ptr();
            if (!target.getClass().isActor())
                throw std::runtime_error("Combat target must be an actor");
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiCombat(target), ptr, checkBoolean(state, 3));
            return 0;
        }>(lua, "_startAiCombat");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            const auto& target = checkObjectOrCell<LObject>(state, 2).ptr();
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiPursue(target), ptr, checkBoolean(state, 3));
            return 0;
        }>(lua, "_startAiPursue");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            const auto& target = checkObjectOrCell<LObject>(state, 2).ptr();
            std::string_view name;
            if (!lua_isnil(state, 3))
                name = checkObjectOrCell<LCell>(state, 3).mStore->getCell()->getNameId();
            const auto duration = static_cast<float>(checkNumber(state, 4));
            const auto dest = checkPosition(state, 5);
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiFollow(getId(target), name, duration, dest.x, dest.y, dest.z, checkBoolean(state, 6)),
                ptr, checkBoolean(state, 7));
            return 0;
        }>(lua, "_startAiFollow");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            const auto& target = checkObjectOrCell<LObject>(state, 2).ptr();
            const auto* cell = checkObjectOrCell<LCell>(state, 3).mStore->getCell();
            const std::string_view name = cell->isExterior() ? std::string_view() : cell->getNameId();
            const int hours = static_cast<int>(std::ceil(static_cast<float>(checkNumber(state, 4)) / 3600.0));
            const auto dest = checkPosition(state, 5);
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiEscort(getId(target), name, hours, dest.x, dest.y, dest.z, checkBoolean(state, 6)), ptr,
                checkBoolean(state, 7));
            return 0;
        }>(lua, "_startAiEscort");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            if (!lua_istable(state, 4))
                throw std::runtime_error("Expected a table of idle animations");
            std::vector<unsigned char> idle;
            const auto count = static_cast<int>(lua_objlen(state, 4));
            idle.reserve(count);
            for (int i = 1; i <= count; ++i)
            {
                lua_pushinteger(state, i);
                lua_gettable(state, 4);
                idle.push_back(checkInteger<unsigned char>(state, -1));
                lua_pop(state, 1);
            }
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiWander(checkInteger(state, 2), checkInteger(state, 3), 0, idle, checkBoolean(state, 5)),
                ptr, checkBoolean(state, 6));
            return 0;
        }>(lua, "_startAiWander");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            const auto dest = checkPosition(state, 2);
            ptr.getClass().getCreatureStats(ptr).getAiSequence().stack(
                MWMechanics::AiTravel(dest.x, dest.y, dest.z, checkBoolean(state, 3)), ptr, checkBoolean(state, 4));
            return 0;
        }>(lua, "_startAiTravel");
        setFunction<+[](lua_State* state) -> int {
            const auto& ptr = checkObjectOrCell<SelfObject>(state, 1).ptr();
            MWBase::Environment::get().getMechanicsManager()->enableLuaAnimations(ptr, checkBoolean(state, 2));
            return 0;
        }>(lua, "_enableLuaAnimations");
        setFunction<+[](lua_State* state) -> int {
            const auto& self = checkObjectOrCell<SelfObject>(state, 1);
            const auto key = checkString(state, 2);
            if (key == "object")
                return pushCachedObject(state, LObject(self));
            if (key == "controls")
            {
                const auto& handle
                    = *static_cast<const std::shared_ptr<SelfObject*>*>(luaL_checkudata(state, 1, selfObjectType));
                pushUserdata(state, controlsType, handle);
                return 1;
            }
            lua_pushvalue(state, 2);
            lua_rawget(state, lua_upvalueindex(1));
            if (!lua_isnil(state, -1))
                return 1;
            lua_pop(state, 1);
            return indexLocalObject(state);
        }>(lua, "__index", 1);
        setFunction<+[](lua_State*) -> int { throw std::runtime_error("Self property is read-only"); }>(
            lua, "__newindex");
        lua_pop(lua, 1);
    }

    LocalScripts::LocalScripts(LuaUtil::LuaState* lua, const LObject& obj, LuaUtil::ScriptTracker* tracker)
        : LuaUtil::ScriptsContainer(lua, "L" + obj.id().toString(), tracker, false)
        , mData(obj)
        , mSelf(std::make_shared<SelfObject*>(&mData))
    {
        lua->protectedStackCall([&](lua_State* state) {
            luaL_newmetatable(state, selfObjectType);
            lua_pop(state, 1);
            LuaUtil::Binding::pushUserdata(state, selfObjectType, mSelf);
            addPackage("numidium.self", state, -1);
            lua_pop(state, 1);
        });
        registerEngineHandlers({ &mOnActiveHandlers, &mOnInactiveHandlers, &mOnConsumeHandlers, &mOnActivatedHandlers,
            &mOnTeleportedHandlers, &mOnAnimationTextKeyHandlers, &mOnPlayAnimationHandlers, &mOnAnimationEndedHandlers,
            &mOnSkillUse, &mOnSkillLevelUp, &mOnJailTimeServed });
    }

    LocalScripts::~LocalScripts()
    {
        *mSelf = nullptr;
    }

    void LocalScripts::setActive(bool active, bool callHandlers)
    {
        mData.mIsActive = active;
        if (callHandlers)
        {
            if (active)
                callEngineHandlers(mOnActiveHandlers);
            else
                callEngineHandlers(mOnInactiveHandlers);
        }
    }

    void LocalScripts::applyStatsCache()
    {
        const auto& ptr = mData.ptr();
        lua_State* lua = mLua.unsafeState();
        for (const auto& [stat, value] : mData.mStatsCache)
        {
            LuaUtil::Binding::StackGuard stack(lua);
            value->push(lua);
            stat(ptr, Native::Value(lua, -1));
        }
        mData.mStatsCache.clear();
    }
}
