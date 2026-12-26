#include "actorstats.hpp"

#include "inventory.hpp"
#include "replicationservice.hpp"
#include "worldbindings.hpp"

#include <cmath>
#include <tuple>
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char type[] = "Numidium.MorrowindStat";

        struct Stat
        {
            WorldBindings* mView;
            ObjectPtr mActor;
            std::string mName;
        };

        int index(lua_State* lua);
        int assign(lua_State* lua);
        int use(lua_State* lua);
        int addExperience(lua_State* lua);
        int setReplicationScope(lua_State* lua);
    }

    void registerActorStats(lua_State* lua)
    {
        if (luaL_newmetatable(lua, type))
        {
            setFunction<index>(lua, "__index");
            setFunction<assign>(lua, "__newindex");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
    }

    void WorldBindings::pushStat(lua_State* lua, const ObjectPtr& actor, std::string_view name)
    {
        auto& ref = mHandles.at(actor.get()).mStats[std::string(name)];
        if (ref)
            ref.push(lua);
        else
        {
            pushUserdata(lua, type, Stat{ this, actor, std::string(name) });
            ref = RegistryRef(lua, -1);
        }
    }

    std::shared_ptr<const StatSheet> actorStats(World& world, const ObjectPtr& actor)
    {
        const auto& state = actor->mState;
        if (!world.authority())
            return state.mMorrowind ? state.mMorrowind->mStats : nullptr;
        if (actor->mStatCache || !world.mInventorySystem)
            return actor->mStatCache;

        const auto& records = world.mInventorySystem->catalog().mActors;
        const auto record = records.find(state.mKind == Kind::Actor ? "record:player" : state.mRecord);
        auto stats = std::make_shared<StatSheet>();
        if (record != records.end())
        {
            const auto bag = world.find("inventory:" + state.mId);
            const auto progress = actor->mMechanics.find("Progress");
            for (const auto& [name, value] : record->second.mAttributes)
                stats->emplace(name, StatValue{ baseStat(actor, name, value) });
            for (const auto& [name, value] : record->second.mSkills)
            {
                const auto key = "Skill:" + name;
                const double bonus = bag && bag->mPrivate.contains(key) ? std::get<double>(bag->mPrivate.at(key)) : 0;
                const double fraction = progress != actor->mMechanics.end() && progress->second.contains(name)
                    ? std::get<double>(progress->second.at(name))
                    : 0;
                stats->emplace(name, StatValue{ baseStat(actor, name, value) + bonus, fraction });
            }
        }
        actor->mStatCache = stats;
        return stats;
    }

    namespace
    {
        const Value* attribute(const Node& actor, const std::string& name)
        {
            for (const auto* values : { &actor.mPrivate, &actor.mState.mAttributes })
                if (auto it = values->find(name); it != values->end())
                    return &it->second;
            return nullptr;
        }

        std::optional<double> number(const Node& actor, const std::string& name)
        {
            if (const auto* value = std::get_if<double>(attribute(actor, name)))
                return *value;
            return {};
        }

        bool vital(std::string_view name)
        {
            return name == "Health" || name == "Fatigue" || name == "Magicka";
        }

        std::optional<StatValue> lookup(World& world, const ObjectPtr& actor, std::string_view name)
        {
            if (const auto stats = actorStats(world, actor))
                if (auto it = stats->find(name); it != stats->end())
                    return it->second;
            return {};
        }

        auto reading(World& world, const ObjectPtr& actor, const std::string& name)
        {
            return std::tuple{ number(*actor, name), number(*actor, "Max" + name), lookup(world, actor, name) };
        }
    }

    void WorldBindings::watchStat(lua_State* lua, const ObjectPtr& actor, const std::string& name)
    {
        auto& event = signal(actor, false, "Stats." + name);
        auto& changes = mHandles.at(actor.get()).mStatChanges;
        if (!changes.contains(name))
        {
            changes[name] = [this, actor, name, last = reading(world(), actor, name)]() mutable {
                const auto next = reading(world(), actor, name);
                return std::exchange(last, next) != next;
            };
        }
        event.push(lua);
    }

    void setBaseStat(World& world, const ObjectPtr& actor, const std::string& name, double value)
    {
        const auto stat = lookup(world, actor, name);
        if (!world.authority() || world.mEvaluating || !actor->mValid || !stat || !std::isfinite(value) || value < 0
            || value > 1000000)
            throw std::invalid_argument("Expected a live actor and a base stat between 0 and 1000000 on SERVER");
        if (stat->mBase == value)
            return;

        const auto bag = world.find("inventory:" + actor->mState.mId);
        const double delta = value - stat->mBase;
        const double modified = number(*actor, name).value_or(stat->mBase) + delta;
        if (stat->mProgress >= 0 && bag && actor->mState.mKind == Kind::Actor)
        {
            auto& bonus = bag->mPrivate.try_emplace("Skill:" + name, 0.).first->second;
            std::get<double>(bonus) += delta;
            world.mInventoryDirty = true;
        }
        else
            actor->mMechanics["BaseStats"][name] = value;
        world.mSimulationDirty = true;
        world.invalidateStats(actor);
        world.setAttribute(actor, name, modified, true);
    }

    namespace
    {
        const Stat& self(lua_State* lua, bool write = false)
        {
            const auto& stat = *static_cast<Stat*>(luaL_checkudata(lua, 1, type));
            if (!stat.mActor->mValid || !stat.mActor->mState.mMorrowind)
                throw std::runtime_error("Actor is no longer available");
            auto& world = stat.mView->world();
            if (write && (!world.authority() || world.mEvaluating))
                throw std::runtime_error("Only SERVER may change actor stats");
            return stat;
        }

        void pushNumber(lua_State* lua, std::optional<double> value)
        {
            if (value)
                lua_pushnumber(lua, *value);
            else
                lua_pushnil(lua);
        }

        int index(lua_State* lua)
        {
            const auto& [view, actor, name] = self(lua);
            auto& world = view->world();
            const std::string key(checkString(lua, 2));
            if (name == "Stats")
            {
                if (vital(key) || key == "Attributes" || key == "Skills")
                    view->pushStat(lua, actor, key);
                else if (key == "Level" || key == "LevelProgress")
                    pushNumber(lua, number(*actor, key));
                else if (key == "CanLevelUp")
                {
                    if (const auto* flag = std::get_if<bool>(attribute(*actor, key)))
                        lua_pushboolean(lua, *flag);
                    else
                        lua_pushnil(lua);
                }
                else if (key == "SetReplicationScope" && world.authority())
                    pushFunction<setReplicationScope>(lua);
                else
                    lua_pushnil(lua);
            }
            else if (name == "Attributes" || name == "Skills")
            {
                const auto stat = lookup(world, actor, key);
                if (stat && (stat->mProgress >= 0) == (name == "Skills"))
                    view->pushStat(lua, actor, key);
                else
                    lua_pushnil(lua);
            }
            else if (key == "Changed")
                view->watchStat(lua, actor, name);
            else if (vital(name))
            {
                if (key == "Current" || key == "Maximum")
                    pushNumber(lua, number(*actor, key == "Current" ? name : "Max" + name));
                else
                    lua_pushnil(lua);
            }
            else if (const auto stat = lookup(world, actor, name))
            {
                if (key == "Base")
                    lua_pushnumber(lua, stat->mBase);
                else if (key == "Modified")
                    lua_pushnumber(lua, number(*actor, name).value_or(stat->mBase));
                else if (key == "Progress" && stat->mProgress >= 0)
                    lua_pushnumber(lua, stat->mProgress);
                else if (key == "Use" && world.authority() && stat->mProgress >= 0)
                    pushFunction<use>(lua);
                else if (key == "AddExperience" && world.authority() && stat->mProgress >= 0)
                    pushFunction<addExperience>(lua);
                else
                    lua_pushnil(lua);
            }
            else
                lua_pushnil(lua);
            return 1;
        }

        int change(lua_State* lua, const Stat& stat, std::string_view action, double value)
        {
            if (!std::isfinite(value) || !stat.mView->mChangeStat)
                throw std::invalid_argument("Expected a finite value and active Morrowind rules");
            if (action == "Use" || action == "AddExperience")
            {
                const auto skill = lookup(stat.mView->world(), stat.mActor, stat.mName);
                if (!skill || skill->mProgress < 0)
                    throw std::invalid_argument("Expected an actor skill");
            }
            stat.mView->mChangeStat.push(lua);
            stat.mView->push(lua, stat.mActor);
            pushString(lua, action);
            pushString(lua, stat.mName);
            lua_pushnumber(lua, value);
            call(lua, 4, 1);
            return 1;
        }

        int assign(lua_State* lua)
        {
            const auto& stat = self(lua, true);
            const auto key = checkString(lua, 2);
            const auto value = checkNumber(lua, 3);
            if (key == "Base")
                setBaseStat(stat.mView->world(), stat.mActor, stat.mName, value);
            else if ((key == "Current" || key == "Maximum") && vital(stat.mName))
                change(lua, stat, key, value);
            else if (key == "Level" && stat.mName == "Stats")
                change(lua, stat, "Level", value);
            else
                throw std::invalid_argument("Read-only or unknown stat property");
            return 0;
        }

        int use(lua_State* lua)
        {
            return change(lua, self(lua, true), "Use", lua_isnoneornil(lua, 2) ? 1 : checkNumber(lua, 2));
        }

        int addExperience(lua_State* lua)
        {
            return change(lua, self(lua, true), "AddExperience", checkNumber(lua, 2));
        }

        int setReplicationScope(lua_State* lua)
        {
            const auto& stat = self(lua, true);
            if (stat.mName != "Stats")
                throw std::invalid_argument("Expected actor stats");
            const auto scope = readScope(lua, 2);
            stat.mView->world().mReplication.edit(stat.mActor).mStatScope = scope;
            return 0;
        }
    }
}
