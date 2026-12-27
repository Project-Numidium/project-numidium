#include "../nativefunction.hpp"
#include "types.hpp"

#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadfact.hpp>
#include <components/lua/util.hpp>

#include "../birthsignbindings.hpp"
#include "../luamanagerimp.hpp"

#include "apps/numidium/mwbase/dialoguemanager.hpp"
#include "apps/numidium/mwbase/inputmanager.hpp"
#include "apps/numidium/mwbase/mechanicsmanager.hpp"
#include "apps/numidium/mwbase/world.hpp"
#include "apps/numidium/mwbase/windowmanager.hpp"
#include "apps/numidium/mwmechanics/npcstats.hpp"
#include "apps/numidium/mwworld/class.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"
#include "apps/numidium/mwworld/globals.hpp"
#include "apps/numidium/mwworld/player.hpp"

namespace
{
    ESM::RefId toBirthSignId(MWLua::Native::Value recordOrId)
    {
        if (const auto* sign = MWLua::readBirthSign(recordOrId.lua, recordOrId.index))
            return sign->mId;
        const auto textId = recordOrId.as<std::string_view>();
        ESM::RefId id = ESM::RefId::deserializeText(textId);
        if (!MWBase::Environment::get().getESMStore()->get<ESM::BirthSign>().search(id))
            throw std::runtime_error("Failed to find birth sign: " + std::string(textId));
        return id;
    }

    ESM::RefId parseFactionId(std::string_view faction)
    {
        ESM::RefId id = ESM::RefId::deserializeText(faction);
        if (!MWBase::Environment::get().getESMStore()->get<ESM::Faction>().search(id))
            return ESM::RefId();
        return id;
    }
}

namespace MWLua
{
    static void verifyPlayer(const Object& player)
    {
        if (player.ptr() != MWBase::Environment::get().getWorld()->getPlayerPtr())
            throw std::runtime_error("The argument must be a player!");
    }

    static void verifyNpc(const MWWorld::Class& cls)
    {
        if (!cls.isNpc())
            throw std::runtime_error("The argument must be a NPC!");
    }

    void addPlayerBindings(lua_State* lua, const Context& context)
    {
        using namespace LuaUtil::Binding;
        lua_newtable(lua);
        lua_pushliteral(lua, "playercontrols");
        lua_setfield(lua, -2, "Controls");
        lua_pushliteral(lua, "playerfighting");
        lua_setfield(lua, -2, "Fighting");
        lua_pushliteral(lua, "playerjumping");
        lua_setfield(lua, -2, "Jumping");
        lua_pushliteral(lua, "playerlooking");
        lua_setfield(lua, -2, "Looking");
        lua_pushliteral(lua, "playermagic");
        lua_setfield(lua, -2, "Magic");
        lua_pushliteral(lua, "playerviewswitch");
        lua_setfield(lua, -2, "ViewMode");
        lua_pushliteral(lua, "vanitymode");
        lua_setfield(lua, -2, "VanityMode");
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "CONTROL_SWITCH");

        MWBase::InputManager* input = MWBase::Environment::get().getInputManager();
        Native::bind(lua, "getControlSwitch", [input](const Object& object, std::string_view key) {
            verifyPlayer(object);
            // Legacy controls poll these switches even when no native window mode is on the stack.
            if ((key == "playercontrols" || key == "playerlooking" || key == "playerviewswitch")
                && MWBase::Environment::get().getWindowManager()->isUiInputCaptured())
                return false;
            return input->getControlSwitch(key);
        });
        Native::bind(lua, "setControlSwitch", [input](const Object& object, std::string_view key, bool v) {
            verifyPlayer(object);
            if (object.isLObject() && !object.isSelfObject())
                throw std::runtime_error("Only player and global scripts can toggle control switches.");
            input->toggleControlSwitch(key, v);
        });
        Native::bind(lua, "isTeleportingEnabled", [](const Object& object) -> bool {
            verifyPlayer(object);
            return MWBase::Environment::get().getWorld()->isTeleportingEnabled();
        });
        Native::bind(lua, "setTeleportingEnabled", [](const Object& object, bool state) {
            verifyPlayer(object);
            if (object.isLObject() && !object.isSelfObject())
                throw std::runtime_error("Only player and global scripts can toggle teleportation.");
            MWBase::Environment::get().getWorld()->enableTeleporting(state);
        });
        Native::bind(lua, "addTopic", [](const Object& object, std::string_view topicId) {
            verifyPlayer(object);

            ESM::RefId topic = ESM::RefId::deserializeText(topicId);
            const ESM::Dialogue* dialogueRecord
                = MWBase::Environment::get().getESMStore()->get<ESM::Dialogue>().search(topic);

            if (!dialogueRecord)
                throw std::runtime_error(
                    "Failed to add topic \"" + std::string(topicId) + "\": topic record not found");

            if (dialogueRecord->mType != ESM::Dialogue::Topic)
                throw std::runtime_error("Failed to add topic \"" + std::string(topicId) + "\": record is not a topic");

            MWBase::Environment::get().getDialogueManager()->addTopic(topic);
        });
        Native::bind(
            lua, "sendMenuEvent", [context](const Object& object, std::string eventName, Native::Value eventData) {
                verifyPlayer(object);
                if (lua_isnone(eventData.lua, eventData.index))
                    lua_pushnil(eventData.lua);
                context.mLuaEvents->addMenuEvent(
                    { std::move(eventName), LuaUtil::serialize(eventData.lua, eventData.index) });
            });

        Native::bind(lua, "getCrimeLevel", [](const Object& o) -> int {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getNpcStats(o.ptr()).getBounty();
        });
        Native::bind(lua, "setCrimeLevel", [](const Object& o, int amount) {
            verifyPlayer(o);
            if (!o.isGObject())
                throw std::runtime_error("Only global scripts can change crime level");
            const MWWorld::Class& cls = o.ptr().getClass();
            cls.getNpcStats(o.ptr()).setBounty(amount);
            if (amount == 0)
                MWBase::Environment::get().getWorld()->getPlayer().recordCrimeId();
        });
        Native::bind(lua, "isCharGenFinished", [](const Object&) -> bool {
            return MWBase::Environment::get().getWorld()->getGlobalFloat(MWWorld::Globals::sCharGenState) == -1;
        });

        Native::constants(lua, "OFFENSE_TYPE",
            { { "Theft", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Theft) },
                { "Assault", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Assault) },
                { "Murder", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Murder) },
                { "Trespassing", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Trespassing) },
                { "SleepingInOwnedBed",
                    static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_SleepingInOwnedBed) },
                { "Pickpocket", static_cast<int>(MWBase::MechanicsManager::OffenseType::OT_Pickpocket) } });
        Native::bind(lua, "_runStandardCommitCrime",
            [](const Object& o, const std::optional<Object> victim, int type, std::string_view faction,
                std::optional<int> arg, std::optional<bool> victimAware) {
                verifyPlayer(o);
                if (victim.has_value() && !victim->ptrOrEmpty().isEmpty())
                    verifyNpc(victim->ptrOrEmpty().getClass());
                if (!o.isGObject())
                    throw std::runtime_error("Only global scripts can commit crime");
                if (type < 0 || type > MWBase::MechanicsManager::OffenseType::OT_Pickpocket)
                    throw std::runtime_error("Invalid offense type");

                ESM::RefId factionId = parseFactionId(faction);
                // If the faction is provided but not found, error out
                if (faction != "" && factionId == ESM::RefId())
                    throw std::runtime_error("Faction does not exist");

                MWWorld::Ptr victimObj = nullptr;
                if (victim.has_value())
                    victimObj = victim->ptrOrEmpty();
                return MWBase::Environment::get().getMechanicsManager()->commitCrime(o.ptr(), victimObj,
                    static_cast<MWBase::MechanicsManager::OffenseType>(type), factionId, arg.value_or(0),
                    victimAware.value_or(false));
            });

        pushBirthSignRecordBindings(lua);
        lua_setfield(lua, -2, "birthSigns");
        Native::bind(lua, "getBirthSign", [](const Object& object) -> std::string {
            verifyPlayer(object);
            return MWBase::Environment::get().getWorld()->getPlayer().getBirthSign().serializeText();
        });
        Native::bind(lua, "setBirthSign", [](const Object& object, Native::Value recordOrId) {
            verifyPlayer(object);
            if (!object.isGObject())
                throw std::runtime_error("Only global scripts can change birth signs");
            MWBase::Environment::get().getWorld()->getPlayer().setBirthSign(toBirthSignId(recordOrId));
        });
    }
}
