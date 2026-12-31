#include "sessionscripts.hpp"
#include <components/misc/streamingprofile.hpp>
#include <components/luav2/sessionrules.hpp>

#include "worldsession.hpp"
#include <components/mwscript/runtime.hpp>

#include <utility>

#include <components/esmloader/worldcontent.hpp>
#include <components/esmloader/recordloader.hpp>
#include <components/luav2/recordservice.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/content.hpp>
#include <components/luav2/physicsservice.hpp>
#include <components/luav2/signal.hpp>
#include <components/luav2/simulation.hpp>

namespace Network
{
    using LuaUtil::Binding::pushString;

    namespace
    {
        // The ESM reader has resolved INFO insertions, overrides and deletions.
        // Preserve that order. Scripts select responses from this private SERVER snapshot.
        void pushDialogueCatalog(lua_State* lua, const EsmLoader::WorldContent& worldData, const LuaV2::RecordCatalog* records)
        {
            lua_createtable(lua, static_cast<int>(worldData.mDialogues.size()), 0);
            int index = 0;
            for (const auto& [id, dialogue] : worldData.mDialogues)
            {
                lua_createtable(lua, 0, 3);
                pushString(lua, dialogue.mStringId.empty() ? id.serializeText() : dialogue.mStringId);
                lua_setfield(lua, -2, "Name");
                lua_pushinteger(lua, dialogue.mType);
                lua_setfield(lua, -2, "Type");
                lua_createtable(lua, static_cast<int>(dialogue.mInfo.size()), 0);
                int position = 0;
                for (const auto& info : dialogue.mInfo)
                {
                    // Keep only the ordered IDs in the VM. Large plugin sets can contain
                    // tens of thousands of INFO records, already held in RecordService.
                    const auto infoId = info.mId.serializeText();
                    if (records && !infoId.empty() && records->find(infoId, "DialogueInfos"))
                    {
                        pushString(lua, infoId);
                        lua_rawseti(lua, -2, ++position);
                        continue;
                    }

                    // Standalone worlds can supply in-memory records without a plugin catalog.
                    const auto record = EsmLoader::describeInfo(info);
                    lua_createtable(lua, 0, static_cast<int>(record.mFields.size()) + 2);
                    pushString(lua, record.mId);
                    lua_setfield(lua, -2, "RecordId");
                    for (const auto& [key, value] : record.mFields)
                    {
                        LuaV2::RecordService::pushField(lua, record, key);
                        lua_setfield(lua, -2, key.c_str());
                    }
                    LuaV2::RecordService::pushField(lua, record, "Conditions");
                    lua_setfield(lua, -2, "Conditions");
                    lua_rawseti(lua, -2, ++position);
                }
                lua_setfield(lua, -2, "Infos");
                lua_rawseti(lua, -2, ++index);
            }
        }
    }

    SessionScripts::SessionScripts(const WorldSession& world, SessionMode mode)
        : mObjects(world.graph())
    {
        if (!mObjects)
            throw std::logic_error("Cannot start a SERVER runtime without a world graph");
        mRuntime.emplace(LuaV2::Role::Server, world.scripts() ? world.scripts() : std::make_shared<LuaV2::Bundle>());
        if (const auto& worldData = world.worldContent(); worldData && !LuaV2::sessionRules(mObjects->mRecords))
        {
            mObjects->mLoadAnimationKeys = worldData->mLoadAnimationKeys;
            // Only the server's own ordered plugins contribute to this snapshot.
            mRuntime->withState([&](lua_State* lua) {
                lua_newtable(lua);
                for (const auto& [id, setting] : worldData->mSettings)
                {
                    LuaV2::addGameSetting(lua, setting);
                    LuaV2::addGameSetting(*mObjects, setting);
                }
                pushDialogueCatalog(lua, *worldData, mObjects->mRecords.get());
                lua_setfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Dialogue");
                LuaV2::prepareTes3Content(lua);
                lua_pop(lua, 1);
            });
        }
        start(world.identity().mId, {}, mode, world.worldContent() ? &world.worldContent()->mScripts : nullptr);
        if (!mObjects->mSimulate)
            throw std::logic_error("SERVER simulation failed to initialize");
    }

    SessionScripts::SessionScripts(std::shared_ptr<const LuaV2::Bundle> scripts, WorldId world, CharacterId local,
        LuaV2::Runtime* application, SessionMode mode, std::shared_ptr<LuaV2::World> objects)
        : mObjects(std::move(objects))
    {
        if (!scripts || (!scripts->hasEntry(LuaV2::Role::Client) && !LuaV2::sessionRules(scripts->mRecords)))
            return;

        if (application)
            mRuntime.emplace(*application, std::move(scripts));
        else
            mRuntime.emplace(LuaV2::Role::Client, std::move(scripts));
        start(world, local, mode);
    }

    void SessionScripts::start(WorldId world, std::optional<CharacterId> local, SessionMode mode,
        const MWScriptServer::Catalog* catalog)
    {
        const auto role = local ? LuaV2::Role::Client : LuaV2::Role::Server;
        const auto player = local ? mObjects->playerFor(local->toString()) : nullptr;
        auto& view = mRuntime->bindWorld(mObjects, player ? player->mState.mId : std::string_view{});
        // Server simulation modules subscribe to validated activation events during setup.
        if (!local)
            mActivation.registerServer(*mRuntime, view);
        LuaV2::registerSimulation(*mRuntime, view, role, mode == SessionMode::Private);
        mRuntime->registerService(
            role, "MultiplayerService", [&](lua_State* lua) { registerMultiplayerService(lua, world, local, mode); });
        LuaV2::registerPhysicsService(*mRuntime, role, view);
        if (local)
        {
            mMovement.registerClient(*mRuntime);
            LuaV2::ActivationService::registerClient(*mRuntime, view);
        }
        else
        {
            if (catalog && !LuaV2::sessionRules(mObjects->mRecords) && !catalog->mScripts.empty())
                mScripts = std::make_shared<MWScriptServer::Runtime>(*catalog, view, *mRuntime, mode == SessionMode::Private);
            mMovement.registerServer(*mRuntime, *mObjects);
        }
        mRuntime->start();
    }

    void SessionScripts::registerMultiplayerService(
        lua_State* lua, WorldId world, std::optional<CharacterId> local, SessionMode mode)
    {
        lua_pushboolean(lua, mode == SessionMode::Private);
        lua_setfield(lua, -2, "IsPrivate");
        lua_pushstring(lua, local ? "Client" : "Server");
        lua_setfield(lua, -2, "Role");
        pushString(lua, world.toString());
        lua_setfield(lua, -2, "WorldId");
        if (local)
        {
            pushString(lua, local->toString());
            lua_setfield(lua, -2, "CharacterId");
        }
        else
        {
            mJoined = &mRuntime->createSignal();
            mLeft = &mRuntime->createSignal();
            mJoined->push(lua);
            lua_setfield(lua, -2, "PlayerJoined");
            mLeft->push(lua);
            lua_setfield(lua, -2, "PlayerLeft");
        }
        mRuntime->stopping().push(lua);
        lua_setfield(lua, -2, "Stopping");
    }

    void SessionScripts::dispatchWorldEvents()
    {
        if (mRuntime)
            mRuntime->dispatchWorldEvents();
    }

    void SessionScripts::stepPaused(double seconds)
    {
        dispatchWorldEvents();
        if (mObjects->mPausedStep)
            mObjects->mPausedStep(seconds);
        // Scripted interruptions can observe an accelerated clock without running ordinary physics or AI.
        if (mScripts && mObjects->mAdvancingTime)
            mScripts->step(0);
    }

    void SessionScripts::step(double seconds)
    {
        Misc::StreamingProfile profile("server.scripts");
        if (mObjects && mObjects->mSimulate)
        {
            if (mObjects->mUpdateRegions)
                mObjects->mUpdateRegions();
            if (mScripts)
                mScripts->step(seconds);
            mObjects->mSimulate(seconds);
        }
        if (mRuntime)
            mRuntime->step(seconds);
    }

    void SessionScripts::initializePlayer(CharacterId character)
    {
        if (mScripts)
            mScripts->joined(mObjects->playerFor(character.toString()));
    }

    void SessionScripts::playerJoined(CharacterId character)
    {
        mRuntime->dispatchWorldEvents();
        if (mJoined)
            mJoined->emit(std::string_view(character.toString()));
    }

    void SessionScripts::playerLeft(CharacterId character)
    {
        mRuntime->dispatchWorldEvents();
        if (mLeft)
            mLeft->emit(std::string_view(character.toString()));
    }
}
