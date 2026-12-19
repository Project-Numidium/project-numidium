#include "sessionscripts.hpp"

#include "worldsession.hpp"
#include <components/mwscript/runtime.hpp>

#include <utility>

#include <components/esmloader/interiordoor.hpp>
#include <components/luav2/bundle.hpp>
#include <components/luav2/content.hpp>
#include <components/luav2/physicsservice.hpp>
#include <components/luav2/signal.hpp>
#include <components/luav2/simulation.hpp>

namespace Network
{
    using LuaUtil::Binding::pushString;

    SessionScripts::SessionScripts(const WorldSession& world, SessionMode mode)
        : mObjects(world.graph())
    {
        mRuntime.emplace(LuaV2::Role::Server, world.scripts() ? world.scripts() : std::make_shared<LuaV2::Bundle>());
        if (const auto& interior = world.interior())
        {
            mObjects->mLoadAnimationKeys = interior->mLoadAnimationKeys;
            // Only the server's own ordered plugins contribute to this snapshot.
            mRuntime->withState([&](lua_State* lua) {
                lua_newtable(lua);
                for (const auto& [id, setting] : interior->mSettings)
                {
                    LuaV2::addGameSetting(lua, setting);
                    LuaV2::addGameSetting(*mObjects, setting);
                }
                LuaV2::prepareTes3Content(lua);
                lua_setfield(lua, LUA_REGISTRYINDEX, "Numidium.Tes3Defaults");
            });
        }
        start(world.identity().mId, {}, mode, world.interior() ? &world.interior()->mScripts : nullptr);
        if (mScripts)
        {
            mObjects->mVoice = [scripts = std::weak_ptr(mScripts), interior = world.interior()](
                const auto& speaker, const auto& actor, auto topic, int roll) {
                auto runtime = scripts.lock();
                if (!runtime)
                    return LuaV2::World::VoiceLine{};
                const auto player = runtime->mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
                return interior->voice(speaker, *runtime, player, topic, roll);
            };
            mObjects->mResponses = [scripts = std::weak_ptr(mScripts), interior = world.interior()](
                const auto& actor, const auto& target, auto topic) {
                auto runtime = scripts.lock();
                if (!runtime)
                    return LuaV2::World::Responses{};
                const auto player = runtime->mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
                return interior->responses(target, runtime.get(), player, topic);
            };
        }
    }

    SessionScripts::SessionScripts(
        std::shared_ptr<const LuaV2::Bundle> scripts, WorldId world, std::shared_ptr<LuaV2::World> objects)
        : mObjects(std::move(objects))
    {
        // The native world already prepared its content before store setup.
        mRuntime.emplace(LuaV2::Role::Server, std::move(scripts));
        start(world, {}, SessionMode::Private);
    }

    SessionScripts::SessionScripts(std::shared_ptr<const LuaV2::Bundle> scripts, WorldId world, CharacterId local,
        LuaV2::Runtime* application, SessionMode mode, std::shared_ptr<LuaV2::World> objects)
        : mObjects(std::move(objects))
    {
        if (!scripts || !scripts->hasEntry(LuaV2::Role::Client))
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
        LuaV2::registerSimulation(*mRuntime, view, role, mode == SessionMode::Private);
        mRuntime->registerService(
            role, "MultiplayerService", [&](lua_State* lua) { registerMultiplayerService(lua, world, local, mode); });
        LuaV2::registerPhysicsService(*mRuntime, role, view);
        if (local)
        {
            mMovement.registerClient(*mRuntime);
            mActivation.registerClient(*mRuntime, view, mRequestedTarget);
        }
        else
        {
            if (catalog && !catalog->mScripts.empty())
                mScripts = std::make_shared<MWScriptServer::Runtime>(*catalog, view, *mRuntime, mode == SessionMode::Private);
            mActivation.registerServer(*mRuntime, view);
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

    std::optional<std::string> SessionScripts::takeActivationRequest()
    {
        return std::exchange(mRequestedTarget, std::nullopt);
    }

    void SessionScripts::dispatchWorldEvents()
    {
        if (mRuntime)
            mRuntime->dispatchWorldEvents();
    }

    void SessionScripts::step(double seconds)
    {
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
