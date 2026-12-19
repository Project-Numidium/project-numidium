#include "../nativefunction.hpp"
#include "types.hpp"

#include "actor.hpp"

#include "servicesoffered.hpp"

#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/resourcehelpers.hpp>

#include "apps/numidium/mwbase/environment.hpp"
#include "apps/numidium/mwbase/mechanicsmanager.hpp"
#include "apps/numidium/mwbase/world.hpp"
#include "apps/numidium/mwmechanics/npcstats.hpp"
#include "apps/numidium/mwworld/class.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"

#include "../classbindings.hpp"
#include "../localscripts.hpp"
#include "../luamanagerimp.hpp"
#include "../racebindings.hpp"
#include "../stats.hpp"

namespace
{
    size_t getValidRanksCount(const ESM::Faction* faction)
    {
        if (!faction)
            return 0;

        for (size_t i = 0; i < faction->mRanks.size(); i++)
        {
            if (faction->mRanks[i].empty())
                return i;
        }

        return faction->mRanks.size();
    }
    ESM::NPC tableToNPC(lua_State* lua, int index)
    {
        const MWLua::Types::DraftTable rec(lua, index);
        auto npc = rec.fromTemplate<ESM::NPC, false>();
        npc.mId = {};
        rec.assign("name", npc.mName);
        rec.model(npc.mModel);
        rec.assign("mwscript", npc.mScript);
        rec.assign("race", npc.mRace);
        rec.assign("class", npc.mClass);
        rec.assign("head", npc.mHead);
        rec.assign("hair", npc.mHair);
        if (const auto faction = rec.get<std::string>("primaryFaction"))
        {
            const auto id = ESM::RefId::deserializeText(*faction);
            const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::Faction>();
            if (!store.search(id))
                throw std::runtime_error("Invalid faction '" + *faction + "' in primaryFaction");
            npc.mFaction = id;
        }
        rec.reverseFlag("isMale", npc.mFlags, ESM::NPC::Female);
        rec.flag("isEssential", npc.mFlags, ESM::NPC::Essential);
        rec.flag("isPersistent", npc.mRecordFlags, ESM::FLAG_Persistent);
        rec.flag("isAutocalc", npc.mFlags, ESM::NPC::Autocalc);
        rec.flag("isRespawning", npc.mFlags, ESM::NPC::Respawn);
        rec.assign("baseDisposition", npc.mNpdt.mDisposition);
        rec.assign("baseGold", npc.mNpdt.mGold);
        rec.assign("bloodType", npc.mBloodType);
        if (!npc.mFaction.empty())
        {
            if (const auto value = rec.get<int>("primaryFactionRank"))
            {
                const auto* faction = MWBase::Environment::get().getESMStore()->get<ESM::Faction>().find(npc.mFaction);
                const auto rank = LuaUtil::fromLuaIndex(*value);
                if (rank < 0 || rank >= static_cast<int64_t>(getValidRanksCount(faction)))
                    throw std::runtime_error("primaryFactionRank: Requested rank " + std::to_string(rank)
                        + " is out of bounds for faction " + npc.mFaction.toDebugString());
                npc.mNpdt.mRank = static_cast<unsigned char>(rank);
            }
        }
        rec.withField("servicesOffered",
            [&](lua_State* state, int field) { npc.mAiData.mServices = MWLua::readActorServices(state, field); });
        return npc;
    }

    ESM::RefId parseFactionId(std::string_view faction)
    {
        ESM::RefId id = ESM::RefId::deserializeText(faction);
        const MWWorld::ESMStore* store = MWBase::Environment::get().getESMStore();
        if (!store->get<ESM::Faction>().search(id))
            throw std::runtime_error("Faction '" + std::string(faction) + "' does not exist");
        return id;
    }

    void verifyPlayer(const MWLua::Object& o)
    {
        if (o.ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
            throw std::runtime_error("The argument must be a player!");
    }

    void verifyNpc(const MWWorld::Class& cls)
    {
        if (!cls.isNpc())
            throw std::runtime_error("The argument must be a NPC!");
    }
}

namespace MWLua
{
    void addNpcBindings(lua_State* lua, const Context& context)
    {
        addNpcStatsBindings(lua, context);

        addRecordFunctionBinding<ESM::NPC>(lua);

        Types::RecordFields<ESM::NPC, false> record(lua, "ESM3_NPC");
        record.idProperty(true);
        record.property<[](const ESM::NPC& rec) -> std::string { return rec.mName; }>("name");
        record.property<[](const ESM::NPC& rec) -> std::string { return rec.mRace.serializeText(); }>("race");
        record.property<[](const ESM::NPC& rec) -> std::string { return rec.mClass.serializeText(); }>("class");
        record.property<[](const ESM::NPC& rec) -> ESM::RefId { return rec.mScript; }>("mwscript");
        record.property<[](const ESM::NPC& rec) -> std::string { return rec.mHair.serializeText(); }>("hair");
        record.property<[](const ESM::NPC& rec) -> int { return (int)rec.mNpdt.mDisposition; }>("baseDisposition");
        record.property<[](const ESM::NPC& rec) -> std::string { return rec.mHead.serializeText(); }>("head");
        record.property<[](const ESM::NPC& rec) -> ESM::RefId { return rec.mFaction; }>("primaryFaction");
        record.property<[](const ESM::NPC& rec) -> int64_t {
            if (rec.mFaction.empty())
                return 0;
            return LuaUtil::toLuaIndex(rec.mNpdt.mRank);
        }>("primaryFactionRank");
        record.model();
        record.property<[](const ESM::NPC& rec) -> bool { return rec.mFlags & ESM::NPC::Essential; }>("isEssential");
        record.property<[](const ESM::NPC& rec) -> bool { return rec.mFlags & ESM::NPC::Autocalc; }>("isAutocalc");
        record.property<[](const ESM::NPC& rec) -> bool { return rec.isMale(); }>("isMale");
        record.property<[](const ESM::NPC& rec) -> bool { return rec.mFlags & ESM::NPC::Respawn; }>("isRespawning");
        record.property<[](const ESM::NPC& rec) -> bool { return rec.mRecordFlags & ESM::FLAG_Persistent; }>(
            "isPersistent");
        record.property<[](const ESM::NPC& rec) -> int { return rec.mNpdt.mGold; }>("baseGold");
        record.property<[](const ESM::NPC& rec) -> int { return rec.mBloodType; }>("bloodType");
        addActorServicesBindings(record);
        record.finish();

        pushClassRecordBindings(lua);
        lua_setfield(lua, -2, "classes");
        pushRaceRecordBindings(lua);
        lua_setfield(lua, -2, "races");

        // This function is game-specific, in future we should replace it with something more universal.
        Native::bind(lua, "isWerewolf", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            if (cls.isNpc())
                return cls.getNpcStats(o.ptr()).isWerewolf();
            else
                throw std::runtime_error("NPC or Player expected");
        });

        Native::bind(lua, "setWerewolf", [context](const Object& obj, bool werewolf) -> void {
            if (obj.isLObject() && !obj.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr& ptr = obj.ptr();
            if (!ptr.getClass().isNpc())
                throw std::runtime_error("NPC or Player expected");
            context.mLuaManager->addAction(
                [obj = Object(ptr), werewolf] {
                    MWBase::Environment::get().getMechanicsManager()->setWerewolf(obj.ptr(), werewolf);
                },
                "setWerewolfAction");
        });

        Native::bind(lua, "getDisposition", [](const Object& o, const Object& player) -> int {
            const MWWorld::Class& cls = o.ptr().getClass();
            verifyPlayer(player);
            verifyNpc(cls);
            return MWBase::Environment::get().getMechanicsManager()->getDerivedDisposition(o.ptr());
        });

        Native::bind(lua, "getBaseDisposition", [](const Object& o, const Object& player) -> int {
            const MWWorld::Class& cls = o.ptr().getClass();
            verifyPlayer(player);
            verifyNpc(cls);
            return cls.getNpcStats(o.ptr()).getBaseDisposition();
        });

        Native::bind(lua, "setBaseDisposition", [](Object& o, const Object& player, int value) {
            if (o.isLObject() && !o.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Class& cls = o.ptr().getClass();
            verifyPlayer(player);
            verifyNpc(cls);
            cls.getNpcStats(o.ptr()).setBaseDisposition(value);
        });

        Native::bind(lua, "modifyBaseDisposition", [](Object& o, const Object& player, int value) {
            if (o.isLObject() && !o.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Class& cls = o.ptr().getClass();
            verifyPlayer(player);
            verifyNpc(cls);
            auto& stats = cls.getNpcStats(o.ptr());
            stats.setBaseDisposition(stats.getBaseDisposition() + value);
        });

        Types::addDraftFunction<tableToNPC>(lua);
        Native::bind(lua, "getFactionRank", [](const Object& actor, std::string_view faction) -> size_t {
            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            const MWMechanics::NpcStats& npcStats = ptr.getClass().getNpcStats(ptr);
            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                if (npcStats.isInFaction(factionId))
                {
                    int factionRank = npcStats.getFactionRank(factionId);
                    return LuaUtil::toLuaIndex(factionRank);
                }
            }
            else
            {
                ESM::RefId primaryFactionId = ptr.getClass().getPrimaryFaction(ptr);
                if (factionId == primaryFactionId)
                    return LuaUtil::toLuaIndex(ptr.getClass().getPrimaryFactionRank(ptr));
            }
            return 0;
        });

        Native::bind(lua, "setFactionRank", [](Object& actor, std::string_view faction, int value) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            const ESM::Faction* factionPtr
                = MWBase::Environment::get().getESMStore()->get<ESM::Faction>().find(factionId);

            auto ranksCount = static_cast<int>(getValidRanksCount(factionPtr));
            if (value <= 0 || value > ranksCount)
                throw std::runtime_error("Requested rank does not exist");

            auto targetRank = LuaUtil::fromLuaIndex(std::clamp(value, 1, ranksCount));

            if (ptr != MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                ESM::RefId primaryFactionId = ptr.getClass().getPrimaryFaction(ptr);
                if (factionId != primaryFactionId)
                    throw std::runtime_error("Only players can modify ranks in non-primary factions");
            }

            MWMechanics::NpcStats& npcStats = ptr.getClass().getNpcStats(ptr);
            if (!npcStats.isInFaction(factionId))
                throw std::runtime_error("Target actor is not a member of faction " + factionId.toDebugString());

            npcStats.setFactionRank(factionId, static_cast<int>(targetRank));
        });

        Native::bind(lua, "modifyFactionRank", [](Object& actor, std::string_view faction, int value) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            if (value == 0)
                return;

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            const ESM::Faction* factionPtr
                = MWBase::Environment::get().getESMStore()->get<ESM::Faction>().search(factionId);
            if (!factionPtr)
                return;

            auto ranksCount = static_cast<int>(getValidRanksCount(factionPtr));

            MWMechanics::NpcStats& npcStats = ptr.getClass().getNpcStats(ptr);

            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                int currentRank = npcStats.getFactionRank(factionId);
                if (currentRank >= 0)
                    npcStats.setFactionRank(factionId, std::clamp(currentRank + value, 0, ranksCount - 1));
                else
                    throw std::runtime_error("Target actor is not a member of faction " + factionId.toDebugString());

                return;
            }

            ESM::RefId primaryFactionId = ptr.getClass().getPrimaryFaction(ptr);
            if (factionId != primaryFactionId)
                throw std::runtime_error("Only players can modify ranks in non-primary factions");

            // If we already changed rank for this NPC, modify current rank in the NPC stats.
            // Otherwise take rank from base NPC record, adjust it and put it to NPC data.
            int currentRank = npcStats.getFactionRank(factionId);
            if (currentRank < 0)
            {
                currentRank = ptr.getClass().getPrimaryFactionRank(ptr);
                npcStats.joinFaction(factionId);
            }

            npcStats.setFactionRank(factionId, std::clamp(currentRank + value, 0, ranksCount - 1));
        });

        Native::bind(lua, "joinFaction", [](Object& actor, std::string_view faction) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                MWMechanics::NpcStats& npcStats = ptr.getClass().getNpcStats(ptr);
                int currentRank = npcStats.getFactionRank(factionId);
                if (currentRank < 0)
                    npcStats.joinFaction(factionId);
                return;
            }

            throw std::runtime_error("Only player can join factions");
        });

        Native::bind(lua, "leaveFaction", [](Object& actor, std::string_view faction) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                ptr.getClass().getNpcStats(ptr).setFactionRank(factionId, -1);
                return;
            }

            throw std::runtime_error("Only player can leave factions");
        });

        Native::bind(lua, "getFactionReputation", [](const Object& actor, std::string_view faction) {
            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            return ptr.getClass().getNpcStats(ptr).getFactionReputation(factionId);
        });

        Native::bind(lua, "setFactionReputation", [](Object& actor, std::string_view faction, int value) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            ptr.getClass().getNpcStats(ptr).setFactionReputation(factionId, value);
        });

        Native::bind(lua, "modifyFactionReputation", [](Object& actor, std::string_view faction, int value) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);

            MWMechanics::NpcStats& npcStats = ptr.getClass().getNpcStats(ptr);
            int existingReputation = npcStats.getFactionReputation(factionId);
            npcStats.setFactionReputation(factionId, existingReputation + value);
        });

        Native::bind(lua, "expel", [](Object& actor, std::string_view faction) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);
            ptr.getClass().getNpcStats(ptr).expell(factionId, false);
        });
        Native::bind(lua, "clearExpelled", [](Object& actor, std::string_view faction) {
            if (actor.isLObject() && !actor.isSelfObject())
                throw std::runtime_error("Local scripts can modify only self");

            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);
            ptr.getClass().getNpcStats(ptr).clearExpelled(factionId);
        });
        Native::bind(lua, "isExpelled", [](const Object& actor, std::string_view faction) {
            const MWWorld::Ptr ptr = actor.ptr();
            ESM::RefId factionId = parseFactionId(faction);
            return ptr.getClass().getNpcStats(ptr).getExpelled(factionId);
        });
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto& actor = Native::read<Object>(state, 1);
            const MWWorld::Ptr ptr = actor.ptr();
            const auto& npcStats = ptr.getClass().getNpcStats(ptr);
            lua_newtable(state);
            if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
            {
                int index = 1;
                for (const auto& [id, _] : npcStats.getFactionRanks())
                {
                    LuaUtil::Binding::pushString(state, id.serializeText());
                    lua_rawseti(state, -2, index++);
                }
            }
            else if (const auto id = ptr.getClass().getPrimaryFaction(ptr); !id.empty())
            {
                LuaUtil::Binding::pushString(state, id.serializeText());
                lua_rawseti(state, -2, 1);
            }
            return 1;
        }>(lua, "getFactions");
    }
}
