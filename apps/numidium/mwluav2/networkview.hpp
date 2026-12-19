#ifndef NUMIDIUM_MWLUAV2_NETWORKVIEW_HPP
#define NUMIDIUM_MWLUAV2_NETWORKVIEW_HPP

#include "../mwworld/ptr.hpp"
#include <components/esm3/loadnpc.hpp>
#include <components/network/prediction.hpp>
#include <components/network/presentationclock.hpp>
#include <components/network/session.hpp>
#include <components/physics/kinematic.hpp>

namespace MWState
{
    class StateManager;
}

namespace LuaV2
{
    class ActorPresentation;
    class Client;
    struct ControlState;
    struct ObjectState;

    // Presentation only. The remote server supplies the actor roster and accepted transforms.
    class NetworkView
    {
    public:
        NetworkView(Network::Session& session, MWState::StateManager& state, Client& client, unsigned id);
        bool blocksLook() const;
        void updatePlayerEquipment();
        void beginGameplay(Client& client);
        void update(ControlState& state, std::span<const int> presses, Client& client);
        MWWorld::Ptr resolve(const ObjectState& object) const;
        std::string objectId(const MWWorld::Ptr& focus) const;
        std::optional<Physics::Hit> cast(const Physics::Query& query) const;

    private:
        struct Avatar
        {
            MWWorld::Ptr mPtr;
        };
        struct Remote : Avatar
        {
            osg::Vec3f mPosition;
            osg::Vec3f mRotation;
        };
        struct Resident : Avatar
        {
            std::uint32_t mGearRevision = 0;
            bool mCreated = false;
            bool mOpen = false;
            std::optional<Physics::KinematicMotion> mMotion;
            double mElapsed = 0;
        };
        std::map<std::string, Resident> mResidents;
        Network::PresentationClock mClock;
        int mWeather = -1;
        void updateMenuAccess(const Attributes& flags);
        int mAllowedMenus = -1;
        std::optional<bool> mSneakVisible;
        void updateEnvironment(double frameSeconds);
        void updateResidents(float dt);
        void updateLoops();
        std::map<std::string, std::pair<MWWorld::Ptr, std::string>> mLoops;
        std::shared_ptr<ActorPresentation> mPresentation;
        int mContentOffset = 0;
        std::string networkObjectId(ESM::FormId ref) const;
        MWWorld::Ptr findPlacedObject(std::uint32_t id) const;
        void changeCell(const std::string& cell, const Network::ActorState& accepted);
        void presentDestination(const Network::ActorState& accepted);
        void beginSceneFrame(float seconds);
        void updateLoadedCells();
        MWWorld::CellStore* remoteCell(Network::ActorId id) const;
        std::map<std::string, MWWorld::CellStore*> mLoadedCells;
        std::string mCell;
        void activateFocus();
        void updateRemotes(float dt);
        void applyEquipment(const MWWorld::Ptr& ptr, const ObjectState& gear, bool resident = false);
        void updateItems();
        struct NativeItem
        {
            ESM::RefId mId;
            std::uint32_t mRevision = 0;
            std::string mModel;
        };
        std::map<std::string, NativeItem> mItemRecords;
        ESM::RefId nativeRecordId(const std::string& key);
        std::map<std::string, MWWorld::Ptr> mPlacedItems;
        std::map<std::string, MWWorld::Ptr> mDroppedItems;
        Network::Session& mSession;
        unsigned mSessionId;
        Network::ActorId mLocal;
        std::shared_ptr<World> mWorld;
        ESM::NPC mPlayerPrototype;
        std::map<Network::ActorId, ESM::RefId> mAvatarRecords;
        std::map<Network::ActorId, Remote> mRemotes;
        MovementService mRules;
        Network::ActorState mAccepted;
        std::optional<Network::Prediction> mPrediction;
        float mLocalSpeed = 0;
        bool mLocalGrounded = false;
        std::optional<Movement> mScripted;
        std::string mStance = "Nothing";
        std::size_t mSpellIndex = 0;
        bool mUsingWeapon = false;
        void endAttack(bool cancel);
        void updateCombat(Client& client, bool enabled, std::span<const int> presses);
        bool mSneaking = false;
    };
}
#endif
