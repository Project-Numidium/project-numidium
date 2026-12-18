#include "privatesession.hpp"

#include <components/luav2/inventory.hpp>

#include <stdexcept>
#include <utility>

namespace Network
{
    namespace
    {
        WorldIdentity localRoster(AccountId account, PrivateIdentity identity)
        {
            // A private save grants its one character to the local player. Never import a remote account.
            WorldIdentity roster{ identity.mWorld, {}, {} };
            roster.mCharacters[account].push_back({ identity.mCharacter, std::string(defaultCharacterName) });
            return roster;
        }
    }

    PrivateSession::PrivateSession(LuaV2::Runtime& application, std::shared_ptr<const LuaV2::Bundle> scripts,
        PrivateIdentity identity, std::shared_ptr<LuaV2::World> objects)
        : mApplication(application)
        , mScripts(std::move(scripts))
        , mIdentity(identity)
        , mLocalAccount(AccountId::generate())
        , mRoster(localRoster(mLocalAccount, identity))
        , mServer(mScripts, identity.mWorld, std::move(objects))
        , mPendingSelection(identity.mCharacter)
    {
    }

    PrivateSession::~PrivateSession()
    {
        mClient.reset();
        if (mActor)
        {
            mRoster.removePlayer(*mActor);
            world().removePlayer("player:1");
            mServer.playerLeft(mIdentity.mCharacter);
        }
    }

    void PrivateSession::worldReady()
    {
        if (!mPendingSelection)
            throw std::logic_error("Private world already admitted its player");
        processSelection();
        receiveAssignment();
    }

    void PrivateSession::processSelection()
    {
        const auto requested = std::exchange(mPendingSelection, std::nullopt);
        const auto* player = mRoster.selectCharacter(mLocalAccount, *requested);
        if (!player)
            throw std::runtime_error("Private character admission failed");

        mActor = player->mActor.mId;
        mPendingAssignment = PlayerAssignment{ mRoster.identity().mId, player->mCharacter, *mActor };
        if (!world().playerFor(player->mCharacter.toString()))
            world().addPlayer("player:1", player->mCharacter.toString(), {}, std::string(defaultCharacterName));
        mServer.playerJoined(player->mCharacter);
    }

    void PrivateSession::replicate()
    {
        const auto viewer = world().find("player:1");
        auto& policies = world().mReplication;
        for (auto& event : std::exchange(world().mOutgoingActivations, {}))
        {
            const auto target = world().find(event.mTarget);
            if (target && policies.visible(target->mState, viewer)
                && (event.mActor.empty() || mReplica->find(event.mActor)))
                mReplica->activated(target->mState, event.mActor, event.mAction, event.mPosition);
        }
        const auto notifyObserver = [&](LuaV2::InventoryTransaction& event) {
            const auto placement = mReplica->find(event.mPlacement);
            if (placement && placement->mState.mParent.starts_with("cell:") && mReplica->find(event.mActor)
                && placement->mState.mRecord == event.mItems.front().mRecord)
            {
                event.mSequence = 0;
                mReplica->reportTransaction(event);
            }
        };
        auto transactions = std::exchange(world().mOutgoingTransactions, {});
        for (auto& event : transactions)
            if (event.mAction == LuaV2::InventoryAction::Pickup && event.mActor != viewer->mState.mActor)
                notifyObserver(event);

        world().sendChanges([&](const LuaV2::ObjectState& state, bool removed) {
            const auto* inventory = world().mInventorySystem;
            if (removed || !policies.visible(state, viewer)
                || (inventory && !inventory->canSee(viewer->mState.mActor, state)))
                mReplica->remove(state.mId);
            else
                mReplica->apply(policies.project(state, viewer), false);
        });
        for (auto& event : transactions)
        {
            if (event.mActor == viewer->mState.mActor)
                mReplica->reportTransaction(std::move(event));
            else if (event.mAction == LuaV2::InventoryAction::Drop)
                notifyObserver(event);
        }
        for (auto& event : std::exchange(policies.mOutgoing, {}))
        {
            if (!event.mPlayer.empty() && event.mPlayer != "player:1")
                continue;
            event.mPlayer.clear();
            mReplica->deliver(event);
        }
    }

    void PrivateSession::receiveAssignment()
    {
        const auto assignment = std::exchange(mPendingAssignment, std::nullopt);
        replicate();
        // World UI can run without a separate CLIENT script in the session.
        mReplica->mRecords = world().mRecords;
        mReplica->mCast = world().mCast;
        mClient.emplace(
            mScripts, assignment->mWorld, assignment->mCharacter, &mApplication, SessionMode::Private, mReplica);
    }

    void PrivateSession::afterSimulation(double seconds)
    {
        if (!mClient)
            return;
        processInventory();
        for (auto& event : std::exchange(mReplica->mReplication.mOutgoing, {}))
        {
            event.mPlayer = "player:1";
            world().deliver(event);
        }
        mServer.step(seconds);
    }

    void PrivateSession::processInventory()
    {
        if (!mClient)
            return;
        const auto player = world().find("player:1");
        auto& pending = mReplica->mInventoryRequests;
        while (!pending.empty())
        {
            const auto request = std::move(pending.front());
            pending.pop_front();
            const bool applied = player && world().mExecuteInventory
                && world().mExecuteInventory(player->mState.mActor, request, false);
            mReplica->reportResult({ request.mSequence, applied });
        }
    }

    std::optional<std::string> PrivateSession::takeActivationRequest()
    {
        return mClient ? mClient->takeActivationRequest() : std::nullopt;
    }

    void PrivateSession::reportActivation(std::string target, LuaV2::ActivationDecision decision)
    {
        mResults.emplace_back(std::move(target), decision);
    }

    void PrivateSession::preRender(double seconds)
    {
        if (!mClient)
            return;
        replicate();
        for (const auto& [target, decision] : mResults)
            mClient->activation().resolved(target, decision);
        mResults.clear();
        mClient->step(seconds);
    }
}
