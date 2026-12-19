#ifndef NUMIDIUM_NETWORK_SESSIONSCRIPTS_H
#define NUMIDIUM_NETWORK_SESSIONSCRIPTS_H

#include "identity.hpp"

#include <components/luav2/activation.hpp>
#include <components/luav2/movement.hpp>
#include <components/luav2/runtime.hpp>
#include <components/luav2/world.hpp>

#include <optional>

namespace MWScriptServer
{
    class Runtime;
    struct Catalog;
}

namespace Network
{
    class WorldSession;

    enum class SessionMode
    {
        Private,
        Multiplayer
    };

    // Network admission supplies session data. The VM itself also works without a session.
    class SessionScripts
    {
    public:
        explicit SessionScripts(const WorldSession& world, SessionMode mode = SessionMode::Multiplayer);
        SessionScripts(
            std::shared_ptr<const LuaV2::Bundle> scripts, WorldId world, std::shared_ptr<LuaV2::World> objects);
        SessionScripts(std::shared_ptr<const LuaV2::Bundle> scripts, WorldId world, CharacterId local,
            LuaV2::Runtime* application, SessionMode mode, std::shared_ptr<LuaV2::World> objects);

        LuaV2::World& world() { return *mObjects; }

        std::optional<LuaV2::Movement> takeMovementRequest() { return mMovement.takeRequest(); }
        const LuaV2::MovementService& movement() const { return mMovement; }
        LuaV2::ActivationService& activation() { return mActivation; }
        std::optional<std::string> takeActivationRequest();
        void dispatchWorldEvents();
        void step(double seconds);
        void initializePlayer(CharacterId character);
        void playerJoined(CharacterId character);
        void playerLeft(CharacterId character);

    private:
        void start(WorldId world, std::optional<CharacterId> local, SessionMode mode,
            const MWScriptServer::Catalog* catalog = nullptr);
        void registerMultiplayerService(
            lua_State* lua, WorldId world, std::optional<CharacterId> local, SessionMode mode);

        std::optional<std::string> mRequestedTarget;
        std::shared_ptr<LuaV2::World> mObjects;
        std::optional<LuaV2::Runtime> mRuntime;
        std::shared_ptr<MWScriptServer::Runtime> mScripts;
        LuaV2::ActivationService mActivation;
        LuaV2::MovementService mMovement;
        LuaV2::RuntimeSignal* mJoined = nullptr;
        LuaV2::RuntimeSignal* mLeft = nullptr;
    };
}

#endif
