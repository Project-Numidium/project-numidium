#ifndef NUMIDIUM_NETWORK_WORLDSESSION_H
#define NUMIDIUM_NETWORK_WORLDSESSION_H

#include "activationprotocol.hpp"
#include "door.hpp"
#include "playerroster.hpp"
#include "protocol.hpp"

#include <components/luav2/inventory.hpp>
#include <components/physics/scene.hpp>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <utility>

namespace EsmLoader
{
    struct WorldContent;
    struct CellContent;
}

namespace LuaV2
{
    struct Bundle;
    class MovementService;
    class InventorySystem;
}

namespace Network
{
    class RegionStream;
    class WorldSession : public PlayerRoster
    {
    public:
        WorldSession(ContentFingerprint fingerprint, std::uint32_t doorId, WorldIdentity identity = {},
            std::shared_ptr<const LuaV2::Bundle> scripts = {});
        WorldSession(ContentFingerprint fingerprint, DoorState door, WorldIdentity identity,
            std::shared_ptr<const LuaV2::Bundle> scripts = {}, std::optional<ContentFingerprint> saveFingerprint = {},
            std::shared_ptr<const EsmLoader::WorldContent> content = {});

        void startObjects();
        void stepKinematics(double seconds);
        void stepDynamics(double seconds);
        double motionTime() const { return mMotionTime; }
        bool loadCellObjects(const std::string& id);
        LuaV2::ObjectPtr resolveScenery(const std::string& cell, std::uint32_t id);
        bool setPlacementEnabled(std::uint32_t id, bool enabled);
        const auto& placementOverrides() const { return mPlacementOverrides; }
        void setExteriorRadius(unsigned radius);
        std::set<std::string> replicationRegion(const std::string& center) const
        {
            return neighbors(center, mExteriorRadius);
        }

        template <class Visitor>
        void forEachSavedObject(Visitor visit) const
        {
            for (const auto& [id, node] : mObjects->objects())
                visit(id, node);
            for (const auto& [cell, nodes] : mDormant)
                for (const auto& node : nodes)
                    visit(node->mState.mId, node);
        }
        LuaV2::InventorySystem& inventory() const { return *mInventory; }

        void finishSpeech(ActorId id, std::uint32_t revision);
        void updateInteraction(ActorId id, std::optional<LuaV2::InteractionChoice> choice);
        const std::set<CharacterId>& changedPositions() const { return mChangedPositions; }
        void clearPositionChanges() { mChangedPositions.clear(); }
        void prepareSpawn(const LuaV2::MovementService& rules);
        std::optional<ActorState> stepPlayer(
            ActorId id, std::optional<MovementIntent> input, const LuaV2::MovementService& rules, double seconds);
        void addPlayer(const ActivePlayer& player, bool initializeInventory = true);
        void addPlayerInventory(ActorId actor, bool initialize);
        const auto& graph() const { return mObjects; }
        const auto& initialItems() const { return mInitialItems; }
        const auto& worldContent() const { return mWorldContent; }
        const auto& scripts() const { return mScripts; }
        ContentFingerprint fingerprint() const { return mFingerprint; }
        ContentFingerprint saveFingerprint() const { return mSaveFingerprint; }
        DoorState door() const { return mDoor; }
        LuaV2::ActivationDecision activate(
            ActorId actor, const ActivationRequest& request, const LuaV2::ActivationService& rules,
            const std::function<void()>& beforeTravel = {}, LuaV2::ActivationFailure* failure = nullptr);

    private:
        std::map<std::string, std::optional<Physics::Scene::LocalBounds>> mItemBounds;
        std::optional<Physics::Scene::LocalBounds> itemBounds(const LuaV2::ObjectState& item);
        bool inReach(const LuaV2::ObjectState& actor, const LuaV2::ObjectState& target,
            const LuaV2::InteractionFocus& focus = {});
        bool canInteract(const LuaV2::ObjectPtr& actor, const LuaV2::ObjectPtr& target,
            const LuaV2::InteractionFocus& focus = {}, LuaV2::ActivationFailure* failure = nullptr);
        void interact(const LuaV2::ObjectPtr& player, const LuaV2::ObjectPtr& target, LuaV2::InteractionInput choice);
        std::uint32_t mNextPage = 0;

        void updateActor(const ActorState& actor, std::string name);
        bool startMechanism(const LuaV2::ObjectState& target, bool open, const std::string& actor);
        void setDoorOpen(const LuaV2::ObjectState& door, bool open, std::string actor = {});
        struct MovingBody
        {
            Physics::Transform mClosed;
            Physics::Transform mOpen;
            std::string mLinked;
        };
        double mMotionTime = 0;
        std::map<std::string, MovingBody> mMovingBodies;
        std::shared_ptr<RegionStream> mStream;
        void updateRegions();
        void predictRegions(const ActorState& actor, const std::string& center, double x, double y, double size);
        bool loadRegion(const std::string& id);
        const EsmLoader::CellContent* loadGeometry(const std::string& id);
        std::set<std::string> neighbors(const std::string& id, int radius) const;
        std::map<std::string, std::shared_ptr<EsmLoader::CellContent>> mLoaded;
        std::map<std::uint32_t, LuaV2::Destination> mPortals;
        // Inactive snapshots are excluded from Luau queries and replication but included in checkpoints.
        std::map<std::string, std::vector<LuaV2::ObjectPtr>> mDormant;
        std::set<std::string> mLiveCells;
        // Include removed placements so installing a plugin never resurrects previously looted items.
        std::map<std::uint32_t, std::string> mInitialItems;
        void suspendCell(const std::string& id);
        std::set<std::string> mPinned;
        int mExteriorRadius = 1;
        void applyPlacement(std::uint32_t id, const std::string& cell, bool enabled);
        void applyCellPlacements(const std::string& id, const EsmLoader::CellContent& cell);
        std::map<std::uint32_t, bool> mPlacementOverrides;
        std::map<std::uint32_t, std::map<std::uint32_t, std::pair<std::string, bool>>> mEnableChildren;
        std::set<std::uint32_t> mDisabledBodies;
        std::map<std::string, std::pair<std::string, Physics::Point>> mPreviousFeet;
        std::map<std::string, std::shared_ptr<Physics::Scene>> mScenes;
        const EsmLoader::CellContent* readRegion(const std::string& id);
        void registerCell(const std::string& id, const EsmLoader::CellContent& cell);
        bool mHasPhysics = false;
        bool travel(
            const LuaV2::ObjectPtr& actor, const LuaV2::Destination& destination, const LuaV2::MovementService& rules);
        std::set<CharacterId> mChangedPositions;

        std::shared_ptr<LuaV2::World> mObjects = std::make_shared<LuaV2::World>();
        std::shared_ptr<LuaV2::InventorySystem> mInventory;
        std::string mCell;
        std::shared_ptr<const LuaV2::Bundle> mScripts;
        std::shared_ptr<const EsmLoader::WorldContent> mWorldContent;
        ContentFingerprint mFingerprint;
        ContentFingerprint mSaveFingerprint;
        DoorState mDoor;
    };
}

#endif
