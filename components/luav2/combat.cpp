#include "combat.hpp"

#include "actorstats.hpp"
#include "call.hpp"
#include "datatypes/math.hpp"
#include "inventory.hpp"
#include "morrowindrecords.hpp"
#include <luav2/inventoryrules.hpp>
#include "recordcatalog.hpp"
#include "replicationservice.hpp"
#include <components/debug/debuglog.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <luav2/timerules.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int requestAttack(lua_State* lua);
        int requestBegin(lua_State* lua);
        int requestRelease(lua_State* lua);
        int requestCancel(lua_State* lua);
        int pendingAttack(lua_State* lua);
        int requestCast(lua_State* lua);
        int requestEnchantment(lua_State* lua);
        int getSpells(lua_State* lua);
        int learnSpell(lua_State* lua);
        int forgetSpell(lua_State* lua);
        int selectMagic(lua_State* lua);
        int selectedMagic(lua_State* lua);
        int recordId(lua_State* lua);
        int stats(lua_State* lua);
        int save(lua_State* lua);
        int load(lua_State* lua);
        int source(lua_State* lua);
        int spend(lua_State* lua);
        int recharge(lua_State* lua);
        int gain(lua_State* lua);
        int visible(lua_State* lua);
        int requestConversation(lua_State* lua);
    }

    void pushActorOperations(lua_State* lua, WorldBindings& view)
    {
        lua_pushlightuserdata(lua, &view);
        setFunction<stats>(lua, "Stats", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<recordId>(lua, "RecordId", 1);
        view.push(lua, view.world().find("simulation"));
        lua_setfield(lua, -2, "Clock");
        lua_pushlightuserdata(lua, &view);
        setFunction<source>(lua, "Source", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<spend>(lua, "Spend", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<load>(lua, "Load", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<save>(lua, "Save", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<gain>(lua, "Gain", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<visible>(lua, "Visible", 1);
        lua_pushlightuserdata(lua, &view);
        setFunction<requestConversation>(lua, "RequestConversation", 1);
    }

    RegistryRef registerCombat(Runtime& runtime, WorldBindings& view, Role role, const RegistryRef& simulation,
        const RegistryRef& native)
    {
        RegistryRef projectiles;
        runtime.registerService(role, "ProjectileService", [&](lua_State* lua) {
            loadText(lua, sProjectiles, "projectiles.lua");
            lua_pushvalue(lua, -2);
            Math::pushVector3Library(lua);
            call(lua, 2, 0);
            projectiles = RegistryRef(lua, -1);
        });
        RegistryRef controller;
        runtime.registerService(role, "CombatService", [&](lua_State* lua) {
            if (role == Role::Client)
            {
                lua_pushlightuserdata(lua, &view);
                setFunction<requestAttack>(lua, "RequestAttack", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestBegin>(lua, "RequestBeginAttack", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestRelease>(lua, "RequestReleaseAttack", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestCancel>(lua, "RequestCancelAttack", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<pendingAttack>(lua, "GetPendingAttack", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestCast>(lua, "RequestCast", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<requestEnchantment>(lua, "RequestEnchantment", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<getSpells>(lua, "GetSpells", 1);
                lua_pushlightuserdata(lua, &view);
                setFunction<selectMagic>(lua, "SelectMagic", 1);
                view.mSelectedMagicChanged.push(lua);
                lua_setfield(lua, -2, "SelectedMagicChanged");
                lua_pushlightuserdata(lua, &view);
                setFunction<selectedMagic>(lua, "GetSelectedMagic", 1);
                return;
            }

            lua_pushlightuserdata(lua, &view);
            setFunction<learnSpell>(lua, "LearnSpell", 1);
            lua_pushlightuserdata(lua, &view);
            setFunction<forgetSpell>(lua, "ForgetSpell", 1);
            view.world().mCombatEnabled = true;
            if (!lua_checkstack(lua, 32))
                throw std::runtime_error("Unable to reserve combat module stack");
            loadText(lua, sCombat, "morrowind/combat.lua");
            lua_pushvalue(lua, -2);
            simulation.push(lua);
            native.push(lua);
            pushActorOperations(lua, view);
            Math::registerTypes(lua);
            pushReplicationScopes(lua);
            view.playerAdded().push(lua);
            lua_setfield(lua, -2, "PlayerAdded");
            view.mInventoryService.push(lua);
            lua_setfield(lua, -2, "Inventory");
            loadText(lua, sTes3Equipment, "morrowind/equipment.lua");
            call(lua, 0, 1);
            lua_setfield(lua, -2, "Equipment");
            MorrowindRecords::pushEnums(lua);
            lua_setfield(lua, -2, "Enum");
            lua_newtable(lua);
            if (const auto* inventory = view.world().mInventorySystem)
            {
                const auto& actors = inventory->catalog().mActors;
                if (const auto player = actors.find("record:player"); player != actors.end())
                {
                    int index = 0;
                    for (const auto& [id, skill] : player->second.mSkills)
                    {
                        pushString(lua, id);
                        lua_rawseti(lua, -2, ++index);
                    }
                }
            }
            lua_setfield(lua, -2, "Skills");
            view.mTime.push(lua);
            lua_setfield(lua, -2, "TimeService");
            loadText(lua, sProgression, "morrowind/progression.lua");
            loadText(lua, sLevelRules, "morrowind/level_rules.lua");
            call(lua, 0, 1);
            call(lua, 1, 1);
            loadText(lua, sMagic, "morrowind/magic.lua");
            MorrowindRecords::pushCollections(lua, view);
            MorrowindRecords::pushEnums(lua);
            loadText(lua, sMagicRules, "morrowind/magic_rules.lua");
            call(lua, 0, 1);
            loadText(lua, sMagicDetection, "morrowind/magic_detection.lua");
            call(lua, 0, 1);
            call(lua, 4, 1);
            native.push(lua);
            lua_getfield(lua, -1, "Settings");
            lua_remove(lua, -2);
            view.mCrime.push(lua);
            Math::pushVector3Library(lua);
            loadText(lua, sAttacks, "morrowind/attacks.lua");
            MorrowindRecords::pushCollections(lua, view);
            call(lua, 1, 1);
            loadText(lua, sDetection, "morrowind/detection.lua");
            call(lua, 0, 1);
            loadText(lua, sTargeting, "morrowind/targeting.lua");
            projectiles.push(lua);
            call(lua, 1, 1);
            loadText(lua, sRespawn, "morrowind/respawn.lua");
            call(lua, 0, 1);
            loadText(lua, sGreetings, "morrowind/greetings.lua");
            call(lua, 0, 1);
            loadText(lua, sCombatController, "morrowind/combat/controller.lua");
            loadText(lua, sCombatWeapons, "morrowind/combat/weapons.lua");
            call(lua, 0, 1);
            loadText(lua, sCombatSpells, "morrowind/combat/spells.lua");
            call(lua, 0, 1);
            loadText(lua, sCombatEffects, "morrowind/combat/effects.lua");
            call(lua, 0, 1);
            loadText(lua, sCombatMovement, "morrowind/combat/movement.lua");
            call(lua, 0, 1);
            loadText(lua, sCombatTargets, "morrowind/combat/targets.lua");
            call(lua, 0, 1);
            call(lua, 5, 1);
            call(lua, 14, 3);
            controller = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.mChangeStat = RegistryRef(lua, -1);
            lua_pop(lua, 1);
            view.mStepCombat = RegistryRef(lua, -1);
            lua_pop(lua, 1);

            loadText(lua, sRest, "morrowind/rest.lua");
            controller.push(lua);
            simulation.push(lua);
            view.mCrime.push(lua);
            MorrowindRecords::pushCollections(lua, view);
            Math::pushVector3Library(lua);
            loadText(lua, sRestRecovery, "morrowind/rest_recovery.lua");
            lua_pushlightuserdata(lua, &view);
            pushFunction<recharge>(lua, 1);
            call(lua, 1, 1);
            call(lua, 6, 1);
            view.mRest = RegistryRef(lua, -1);
            lua_pop(lua, 1);
        });
        return controller;
    }

    void stepCombat(WorldBindings& view, double seconds)
    {
        auto& world = view.world();
        auto commands = std::exchange(world.mCombatInputs, {});
        auto consumables = std::exchange(world.mConsumables, {});
        try
        {
            runProtected(view.mStepCombat.state(), [&](lua_State* lua) {
                view.mStepCombat.push(lua);
                lua_pushnumber(lua, seconds);
                lua_newtable(lua);
                int index = 0;
                const auto append = [&](const ObjectPtr& actor, const char* action,
                                        const std::string& id, std::uint32_t sequence) {
                    if (!actor->mValid)
                        return;
                    lua_newtable(lua);
                    view.push(lua, actor);
                    lua_setfield(lua, -2, "Actor");
                    lua_pushstring(lua, action);
                    lua_setfield(lua, -2, "Action");
                    pushString(lua, id);
                    lua_setfield(lua, -2, "Source");
                    lua_pushnumber(lua, sequence);
                    lua_setfield(lua, -2, "Sequence");
                    lua_rawseti(lua, -2, ++index);
                };
                for (const auto& [actor, id] : consumables)
                    append(actor, "Consume", id, 0);
                for (const auto& [actor, request] : commands)
                {
                    const char* action;
                    if (request.mAction == CombatAction::BeginAttack)
                        action = "Begin";
                    else if (request.mAction == CombatAction::ReleaseAttack)
                        action = "Release";
                    else if (request.mAction == CombatAction::CancelAttack)
                        action = "Cancel";
                    else if (request.mAction == CombatAction::Attack)
                        action = "Attack";
                    else
                        action = request.mAction == CombatAction::Cast ? "Cast" : "Enchantment";
                    append(actor, action, request.mSource, request.mSequence);
                }
                call(lua, 2, 0);
            });
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "Combat simulation failed: " << error.what();
        }
    }

    namespace
    {
        WorldBindings& bindings(lua_State* lua)
        {
            auto& view = *static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (view.world().mEvaluating)
                throw std::logic_error("Combat is unavailable while evaluating an action");
            return view;
        }

        int request(lua_State* lua, CombatAction action)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            std::string id;
            if (action == CombatAction::BeginAttack && !lua_isnoneornil(lua, 2))
                id = checkString(lua, 2);
            if (action == CombatAction::Cast)
                id = checkString(lua, 2);
            if (action == CombatAction::Enchantment)
                id = checkObject(lua, 2, view)->mState.mId;
            if (id.size() > 384 || world.mCombatRequests.size() >= 8
                || (action == CombatAction::BeginAttack && id.size() > 32)
                || ((action == CombatAction::Cast || action == CombatAction::Enchantment) && id.empty()))
                throw std::invalid_argument("Invalid combat request or full queue");
            world.mCombatRequests.push_back({ ++world.mNextCombatRequest, action, id });
            if (action == CombatAction::BeginAttack || action == CombatAction::ReleaseAttack
                || action == CombatAction::CancelAttack)
                world.mPredictedAttack = world.mCombatRequests.back();
            lua_pushnumber(lua, world.mNextCombatRequest);
            return 1;
        }

        int pendingAttack(lua_State* lua)
        {
            const auto& intent = bindings(lua).world().mPredictedAttack;
            if (!intent)
                return 0;
            lua_pushnumber(lua, intent->mSequence);
            lua_pushstring(lua, intent->mAction == CombatAction::BeginAttack ? "Begin"
                : intent->mAction == CombatAction::ReleaseAttack ? "Release" : "Cancel");
            pushString(lua, intent->mSource);
            return 3;
        }

        int requestBegin(lua_State* lua) { return request(lua, CombatAction::BeginAttack); }
        int requestRelease(lua_State* lua) { return request(lua, CombatAction::ReleaseAttack); }
        int requestCancel(lua_State* lua) { return request(lua, CombatAction::CancelAttack); }
        int requestAttack(lua_State* lua) { return request(lua, CombatAction::Attack); }
        int requestCast(lua_State* lua) { return request(lua, CombatAction::Cast); }
        int requestEnchantment(lua_State* lua) { return request(lua, CombatAction::Enchantment); }

        int selectMagic(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            std::string source;
            const bool item = !lua_isnoneornil(lua, 3);
            if (item)
                source = checkObject(lua, 3, view)->mState.mId;
            else if (!lua_isnoneornil(lua, 2))
                source = checkString(lua, 2);
            if (source.size() > 384)
                throw std::invalid_argument("Invalid cast source");
            if (world.mSelectedMagic == source && world.mSelectedItem == item)
                return 0;
            world.mSelectedMagic = std::move(source);
            world.mSelectedItem = item;
            view.mSelectedMagicChanged.emit();
            return 0;
        }

        int selectedMagic(lua_State* lua)
        {
            auto& world = bindings(lua).world();
            if (world.mSelectedMagic.empty())
                return 0;
            pushString(lua, world.mSelectedMagic);
            lua_pushboolean(lua, world.mSelectedItem);
            return 2;
        }

        int setKnown(lua_State* lua, bool learn)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 2, view);
            const auto spell = checkObject(lua, 3, view);
            if (actor->mState.mKind != Kind::Actor || !spell->mDefinition || !spell->mDefinition->mType->isA("SpellRecord"))
                throw std::invalid_argument("Expected a player actor and spell record");
            const auto& id = spell->mDefinition->mId;
            const auto bag = world.find("inventory:" + actor->mState.mId);
            auto* inventory = world.mInventorySystem;
            if (!bag || !inventory || (!inventory->catalog().mMagic.contains("spell:" + id) && !inventory->catalog().mSpells.contains(id))
                || inventory->knowsSpell(bag, id) == learn)
            {
                lua_pushboolean(lua, false);
                return 1;
            }
            const auto player = inventory->catalog().mActors.find("record:player");
            if (!learn && (player == inventory->catalog().mActors.end() || !player->second.mSpells.contains(id)))
                bag->mPrivate.erase("Spell:" + id);
            else
                bag->mPrivate["Spell:" + id] = learn;
            auto state = bag->mState;
            ++state.mRevision;
            world.put(std::move(state));
            lua_pushboolean(lua, true);
            return 1;
        }

        int learnSpell(lua_State* lua) { return setKnown(lua, true); }
        int forgetSpell(lua_State* lua) { return setKnown(lua, false); }

        int getSpells(lua_State* lua)
        {
            lua_newtable(lua);
            int index = 0;
            for (const auto& id : bindings(lua).world().mSpells)
            {
                pushString(lua, id);
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        void fields(lua_State* lua, const Attributes& values)
        {
            for (const auto& [name, value] : values)
            {
                if (auto number = std::get_if<double>(&value))
                    lua_pushnumber(lua, *number);
                else if (auto flag = std::get_if<bool>(&value))
                    lua_pushboolean(lua, *flag);
                else
                    pushString(lua, std::get<std::string>(value));
                lua_setfield(lua, -2, name.c_str());
            }
        }

        int load(lua_State* lua)
        {
            auto node = checkObject(lua, 1, bindings(lua));
            const bool filtered = lua_istable(lua, 2);
            lua_newtable(lua);
            if (lua_type(lua, 2) == LUA_TSTRING)
            {
                const auto group = node->mMechanics.find(std::string(checkString(lua, 2)));
                if (group != node->mMechanics.end())
                    fields(lua, group->second);
                return 1;
            }
            // A trusted simulation module can request just the groups it ticks.
            // Keep the snapshot independent of writes made while stepping them.
            const auto matches = [&](const std::string& name) {
                const int count = lua_objlen(lua, 2);
                for (int i = 1; i <= count; ++i)
                {
                    lua_rawgeti(lua, 2, i);
                    const bool match = name.starts_with(checkString(lua, -1));
                    lua_pop(lua, 1);
                    if (match)
                        return true;
                }
                return false;
            };
            for (const auto& [name, values] : node->mMechanics)
            {
                if (name.starts_with("Stolen/") || (filtered && !matches(name)))
                    continue;
                lua_newtable(lua);
                fields(lua, values);
                lua_setfield(lua, -2, name.c_str());
            }
            return 1;
        }

        int save(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto node = checkObject(lua, 1, view);
            std::string name(checkString(lua, 2));
            if (lua_isnil(lua, 3))
                node->mMechanics.erase(name);
            else
            {
                Attributes values;
                lua_pushnil(lua);
                while (lua_next(lua, 3))
                {
                    const std::string key(checkString(lua, -2));
                    if (lua_isboolean(lua, -1))
                        values[key] = checkBoolean(lua, -1);
                    else if (lua_type(lua, -1) == LUA_TNUMBER && std::isfinite(checkNumber(lua, -1)))
                        values[key] = checkNumber(lua, -1);
                    else if (lua_type(lua, -1) == LUA_TSTRING)
                        values[key] = std::string(checkString(lua, -1));
                    else
                        throw std::invalid_argument("Invalid saved combat field");
                    lua_pop(lua, 1);
                }
                node->mMechanics[name] = std::move(values);
            }
            if (name == "Progress")
                view.world().invalidateStats(node);
            if ((name.starts_with("Effect") && lua_toboolean(lua, 4)) || name == "PowerUses"
                || name == "FactionRanks" || name == "Expelled" || name == "SkillIncreases" || name == "Reputation")
                view.world().refresh("player:" + std::to_string(node->mState.mNetworkId));
            if (name.starts_with("Stolen/"))
            {
                const auto record = "record:" + name.substr(7);
                for (const auto& [id, object] : view.world().objects())
                    if (object->mState.mRecord == record)
                        view.world().refresh(id);
            }
            if (lua_toboolean(lua, 4))
                view.world().mSimulationDirty = true;
            return 0;
        }

        int recordId(lua_State* lua)
        {
            const auto object = checkObject(lua, 1, bindings(lua));
            std::string_view id = object->mState.mRecord;
            if (id.starts_with("record:"))
                id.remove_prefix(7);
            pushString(lua, id);
            return 1;
        }

        int stats(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            auto node = checkObject(lua, 1, view);
            auto& catalog = world.mInventorySystem->catalog();
            const auto& state = node->mState;
            const std::string key = state.mKind == Kind::Actor ? "record:player" : state.mRecord;
            lua_newtable(lua);
            pushString(lua, state.mModel);
            lua_setfield(lua, -2, "Model");
            lua_pushboolean(lua, state.mGrounded);
            lua_setfield(lua, -2, "Grounded");
            if (const auto it = catalog.mCombatStats.find(key); it != catalog.mCombatStats.end())
                fields(lua, it->second);
            const auto selected = node->mMechanics.find("MWClass");
            if (selected != node->mMechanics.end())
                fields(lua, selected->second);
            else if (const auto record = catalog.mRecords.find(key);
                     record != catalog.mRecords.end() && record->second.mMorrowind)
            {
                const auto skills = catalog.mCombatStats.find(
                    "class:" + Misc::StringUtils::lowerCase(record->second.mMorrowind->mClass));
                if (skills != catalog.mCombatStats.end())
                    fields(lua, skills->second);
            }
            if (isA(state.mKind, "Actor"))
            {
                const auto sheet = actorStats(world, node);
                for (const auto& [id, stat] : *sheet)
                {
                    lua_pushnumber(lua, stat.mBase);
                    lua_setfield(lua, -2, id.c_str());
                }
            }
            return 1;
        }

        int gain(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            const auto actor = checkObject(lua, 1, view);
            const std::string skill(checkString(lua, 2));
            const auto& catalog = world.mInventorySystem->catalog();
            const auto it = catalog.mSkillUse.find(skill);
            const auto sheet = actorStats(world, actor);
            const auto entry = sheet->find(skill);
            if (entry == sheet->end() || entry->second.mProgress < 0)
                throw std::invalid_argument("Unknown actor skill");
            if (!lua_isnoneornil(lua, 3))
                setBaseStat(world, actor, skill, entry->second.mBase + checkNumber(lua, 3));
            const auto specialization = catalog.mSkillUse.find("Specialization:" + skill);
            lua_pushnumber(lua, it == catalog.mSkillUse.end() ? 1 : it->second);
            lua_pushnumber(lua, specialization == catalog.mSkillUse.end() ? -1 : specialization->second);
            const auto governing = catalog.mGoverningAttributes.find(skill);
            if (governing == catalog.mGoverningAttributes.end())
                return 2;
            pushString(lua, governing->second);
            return 3;
        }

        int requestConversation(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto actor = checkObject(lua, 1, view);
            const auto speaker = checkObject(lua, 2, view);
            view.world().mRequestedConversations.try_emplace(actor->mState.mId, speaker->mState.mId);
            return 0;
        }

        int visible(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto from = checkObject(lua, 1, view);
            const auto to = checkObject(lua, 2, view);
            auto a = from->mState.mPosition;
            auto b = to->mState.mPosition;
            a.mZ += static_cast<float>(checkNumber(lua, 3));
            b.mZ += static_cast<float>(checkNumber(lua, 4));
            const auto& sight = view.world().mInventorySystem->mCellLineOfSight;
            lua_pushboolean(lua, !sight || sight(from->mState, a, b, to->mState.mNetworkId));
            return 1;
        }

        void pushEffects(lua_State* lua, const InventoryCatalog& catalog, const MagicSource& source, int& index)
        {
            for (const auto& effect : source.mEffects)
            {
                lua_newtable(lua);
                const auto it = catalog.mEffects.find(effect.mId);
                if (it != catalog.mEffects.end())
                    fields(lua, it->second);
                fields(lua, { { "Id", effect.mId }, { "Stat", effect.mStat }, { "Range", double(effect.mRange) },
                    { "Area", double(effect.mArea) }, { "Duration", double(effect.mDuration) },
                    { "Min", double(effect.mMin) }, { "Max", double(effect.mMax) } });
                lua_rawseti(lua, -2, ++index);
            }
        }

        int source(lua_State* lua)
        {
            auto& view = bindings(lua);
            auto& world = view.world();
            auto& inventory = *world.mInventorySystem;
            const auto& catalog = inventory.catalog();
            const auto actor = checkObject(lua, 1, view);
            const auto bag = world.find("inventory:" + actor->mState.mId);
            const auto action = checkString(lua, 2);
            const std::string id(checkString(lua, 3));
            if (!bag && (action != "Cast" || actor->mState.mKind == Kind::Actor))
                return 0;
            std::string sourceId = id;
            ObjectPtr item;
            if (action == "Cast")
            {
                const auto entry = catalog.mActors.find(actor->mState.mRecord);
                if (actor->mState.mKind == Kind::Actor ? !inventory.knowsSpell(bag, id)
                    : entry == catalog.mActors.end() || !entry->second.mSpells.contains(id))
                    return 0;
                sourceId = "spell:" + id;
            }
            else if (action == "Enchantment")
            {
                item = world.find(id);
                if (!item || !item->mState.mStack || item->mState.mParent != bag->mState.mId)
                    return 0;
                if (const auto it = catalog.mEnchantments.find(item->mState.mRecord); it != catalog.mEnchantments.end())
                    sourceId = "enchantment:" + it->second;
                else
                    return 0;
            }
            const auto it = catalog.mMagic.find(sourceId);
            if (it == catalog.mMagic.end())
                return 0;
            const auto& magic = it->second;
            lua_newtable(lua);
            fields(lua, { { "Cost", double(magic.mCost) }, { "Type", double(magic.mType) } });
            if (item)
            {
                view.push(lua, item);
                lua_setfield(lua, -2, "Item");
            }
            lua_newtable(lua);
            int index = 0;
            pushEffects(lua, catalog, magic, index);
            lua_setfield(lua, -2, "Effects");
            return 1;
        }

        int recharge(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto item = checkObject(lua, 1, view);
            const auto amount = checkNumber(lua, 2);
            const auto maximum = checkNumber(lua, 3);
            if (!item->mState.mStack || !(amount > 0 && maximum > 0) || !std::isfinite(maximum))
                return 0;
            const float charge = item->mState.mStack->mCharge;
            if (charge < 0 || charge >= maximum)
                return 0;
            auto state = item->mState;
            state.mStack->mCharge = static_cast<float>(std::min<double>(maximum, charge + amount));
            ++state.mRevision;
            view.world().put(std::move(state));
            view.world().mInventoryDirty = true;
            return 0;
        }

        int spend(lua_State* lua)
        {
            auto& view = bindings(lua);
            const auto item = checkObject(lua, 1, view);
            lua_pushboolean(lua, view.world().mInventorySystem->spend(item, checkInteger<int>(lua, 2),
                checkInteger<int>(lua, 3), checkBoolean(lua, 4),
                lua_isnoneornil(lua, 5) ? -1 : checkInteger<int>(lua, 5)));
            return 1;
        }
    }

    std::vector<std::string> InventorySystem::spellbook(const ObjectPtr& bag) const
    {
        std::vector<std::string> spells;
        if (!bag)
            return spells;
        if (const auto it = catalog().mActors.find("record:player"); it != catalog().mActors.end())
            for (const auto& id : it->second.mSpells)
                if (!bag->mPrivate.contains("Spell:" + id) && knowsSpell(bag, id))
                    spells.push_back(id);
        for (const auto& [key, value] : bag->mPrivate)
        {
            if (key.starts_with("Spell:") && knowsSpell(bag, key.substr(6)))
                spells.push_back(key.substr(6));
        }
        return spells;
    }

    bool InventorySystem::spend(const ObjectPtr& item, int wear, int charge, bool consume, int maximum)
    {
        if (!item || !item->mValid || !item->mState.mStack || wear < 0 || charge < 0)
            return false;
        auto state = item->mState;
        const auto bag = mWorld.find(state.mParent);
        if (!bag || bag->mState.mKind != Kind::Inventory)
            return false;
        auto& stack = *state.mStack;
        if (charge)
        {
            if (maximum < 0)
                maximum = maxCharge(item);
            const float available = stack.mCharge < 0 ? static_cast<float>(maximum) : stack.mCharge;
            if (available < charge)
                return false;
            stack.mCharge = available - charge;
        }
        if (wear && stack.mCondition > 0)
            stack.mCondition = std::max(0, stack.mCondition - wear);
        if (consume)
            --stack.mCount;
        const auto previousSlot = stack.mSlot;
        if (!stack.mSlot.empty() && (!stack.mCount || (wear && stack.mCondition == 0)))
        {
            auto equipment = mWorld.find("equipment:" + bag->mState.mParent)->mState;
            equipment.mSlots.erase(stack.mSlot);
            ++equipment.mRevision;
            stack.mSlot.clear();
            mWorld.put(std::move(equipment));
        }
        ++state.mRevision;
        if (stack.mCount)
            mWorld.put(std::move(state));
        else
            mWorld.remove(state.mId);
        auto changed = bag->mState;
        ++changed.mRevision;
        mWorld.put(std::move(changed));
        mWorld.mInventoryDirty = true;
        if (consume)
            updateLoad(bag->mState.mParent);
        if (!previousSlot.empty() && (!item->mValid || item->mState.mStack->mSlot.empty()) && mWorld.mEquipmentChanged)
            mWorld.mEquipmentChanged(
                { mWorld.find(bag->mState.mParent), item, previousSlot, InventoryAction::Unequip });
        return true;
    }
}
