#ifndef NUMIDIUM_NETWORK_PRIVATESESSION_H
#define NUMIDIUM_NETWORK_PRIVATESESSION_H

#include "identityprotocol.hpp"
#include "playerroster.hpp"
#include "sessionscripts.hpp"

namespace Network
{
    struct PrivateIdentity
    {
        WorldId mWorld = WorldId::generate();
        CharacterId mCharacter = CharacterId::generate();
    };

    // The engine already has a world. Only admission, scripts and the local link live here.
    class PrivateSession
    {
    public:
        PrivateSession(LuaV2::Runtime& application, std::shared_ptr<const LuaV2::Bundle> scripts,
            PrivateIdentity identity, std::shared_ptr<LuaV2::World> objects = std::make_shared<LuaV2::World>());
        ~PrivateSession();

        LuaV2::World& world() { return mServer.world(); }
        void worldReady();
        std::shared_ptr<LuaV2::World> replica() const { return mReplica; }
        void processInventory();
        std::optional<std::string> takeActivationRequest();
        bool admitted() const { return mActor.has_value(); }
        LuaV2::ActivationService& activation() { return mServer.activation(); }
        std::optional<LuaV2::Movement> takeMovementRequest()
        {
            return mClient ? mClient->takeMovementRequest() : std::nullopt;
        }
        bool allowsMovement(const LuaV2::Movement& movement) const
        {
            return admitted() && mServer.movement().allows(mIdentity.mCharacter.toString(), movement);
        }
        void reportActivation(std::string target, LuaV2::ActivationDecision decision);
        void afterSimulation(double seconds);
        void preRender(double seconds);

        const PrivateIdentity& identity() const { return mIdentity; }

    private:
        void replicate();
        void processSelection();
        void receiveAssignment();

        LuaV2::Runtime& mApplication;
        std::shared_ptr<const LuaV2::Bundle> mScripts;
        PrivateIdentity mIdentity;
        AccountId mLocalAccount;
        PlayerRoster mRoster;
        SessionScripts mServer;
        std::shared_ptr<LuaV2::World> mReplica = std::make_shared<LuaV2::World>(false);
        std::optional<SessionScripts> mClient;

        // Single-slot queues. Replacing the world discards even undelivered messages.
        std::optional<CharacterId> mPendingSelection;
        std::optional<PlayerAssignment> mPendingAssignment;
        std::optional<ActorId> mActor;
        std::vector<std::pair<std::string, LuaV2::ActivationDecision>> mResults;
    };
}

#endif
