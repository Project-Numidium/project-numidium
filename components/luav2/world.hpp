#ifndef NUMIDIUM_COMPONENTS_LUAV2_WORLD_H
#define NUMIDIUM_COMPONENTS_LUAV2_WORLD_H

#include <components/persistence/serialization.hpp>
#include <components/physics/character.hpp>
#include <components/physics/kinematic.hpp>
#include <components/physics/query.hpp>

#include "activationtypes.hpp"
#include "interaction.hpp"
#include "inventorytypes.hpp"
#include "morrowindactor.hpp"
#include "replication.hpp"
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace Navigation
{
    class Navigator;
    struct Agent;
}

namespace LuaV2
{
    class RecordCatalog;
    struct RecordDefinition;

    enum class Kind : std::uint8_t
    {
        Object,
        Cell,
        Player,
        Character,
        WorldObject,
        Actor,
        NPC,
        Creature,
        Activator,
        Door,
        Container,
        Static,
        Item,
        Armor,
        Book,
        Ingredient,
        Weapon,
        Apparatus,
        Clothing,
        Light,
        Lockpick,
        Miscellaneous,
        Potion,
        Probe,
        Repair,
        Inventory,
        Equipment,
        Record
    };

    std::string_view className(Kind kind);
    bool isA(Kind kind, std::string_view name);

    using Point = Physics::Point;

    // Preserve the source location even if an activation moves the player into another cell.
    struct ActivationEvent
    {
        std::string mTarget;
        std::string mActor;
        std::string mAction;
        Point mPosition;
        Kind mKind;
        std::string mRecord;
    };

    // Content records are read locally. Only runtime definitions travel with a record snapshot.
    struct RecordData
    {
        std::string mCollection;
        std::vector<Attributes> mEffects;
        bool mGenerated = false;
        bool mMutable = false;
        bool operator==(const RecordData&) const = default;
    };

    // Flattened content dependency. A zero root means the placement controls itself.
    struct EnableLink
    {
        std::uint32_t mRoot = 0;
        bool mInverted = false;
        bool mDisabled = false;
    };

    struct ActorLife
    {
        bool mDead = false;
        std::optional<double> mHealth;
        std::optional<double> mRecoverAt;
    };

    // A spatial query never grants a mutable handle or activates a streamed cell.
    struct ReferenceSnapshot
    {
        std::string mId;
        std::string mRecord;
        std::string mCell;
        std::string mSpace;
        Point mPosition;
        Point mRotation;
        bool mDisabled = false;
        bool mActive = false;
        EnableLink mEnableLink;
        std::optional<ActorLife> mActorLife;
    };

    struct ObjectState
    {
        std::string mId;
        Kind mKind = Kind::Object;
        std::string mName;
        std::string mParent;
        std::string mRecord;
        std::string mModel;
        std::string mCharacter;
        std::string mActor;
        Point mPosition;
        Point mRotation;
        bool mOpen = false;
        std::uint32_t mRevision = 0;
        std::uint32_t mNetworkId = 0;
        std::uint32_t mTravelSequence = 0;
        Physics::Point mInertia;
        Physics::RecoveryState mRecovery;
        bool mGrounded = false;
        Physics::ActorBounds mBounds;
        Attributes mAttributes;
        std::optional<ItemStack> mStack;
        float mCapacity = -1;
        float mEncumbrance = -1;
        bool mResolved = false;
        // Public appearance only. Private item identities stay under Inventory.
        std::map<std::string, std::string> mSlots;
        std::optional<MorrowindActor> mMorrowind;
        std::optional<Interaction> mInteraction;
        std::optional<Speech> mSpeech;
        std::optional<Physics::KinematicMotion> mMotion;
        std::vector<Physics::RigidState> mRigidBodies;
        std::shared_ptr<const RecordData> mRecordData;
        // Per-recipient data, populated only on a projected copy. Never persisted.
        std::map<std::string, Attributes> mViewerData;
        bool operator==(const ObjectState&) const = default;
    };

    bool isSolidActor(const ObjectState& state);
    bool sharesSpace(std::string_view cell, std::string_view other);

    struct Node
    {
        ObjectState mState;
        Attributes mPrivate;
        bool mFlying = false; // SERVER movement mode from the last physics step.
        bool mOnSlope = false; // Steep contact retains sliding inertia for server-driven actors.
        const RecordDefinition* mDefinition = nullptr;
        std::shared_ptr<const RecordDefinition> mRuntimeDefinition;
        // Server-only groups of game state, including in-flight and active effects.
        std::map<std::string, Attributes> mMechanics;
        // Only player actors allocate these maps. Never copy them into replicated ObjectState.
        struct CharacterData
        {
            Persistence::Value::Map mPortable;
            Persistence::Value::Map mLocal;
        };

        std::unique_ptr<CharacterData> mPages;

        CharacterData& pages()
        {
            if (!mPages)
                mPages = std::make_unique<CharacterData>();
            return *mPages;
        }
        std::shared_ptr<const StatSheet> mStatCache;
        bool mValid = true;
        bool mDirty = false;
        std::shared_ptr<Navigation::Agent> mNavigationAgent;
    };

    using ObjectPtr = std::shared_ptr<Node>;

    // A CLIENT hit may refer to a runtime actor or a dropped item without a numeric physics body.
    struct ClientHit
    {
        Physics::Hit mHit;
        std::string mObjectId;
    };
    using ObjectFilter = std::function<bool(std::string_view)>;
    using ClientRaycast
        = std::function<std::optional<ClientHit>(const Physics::Query&, bool ignoreActors, const ObjectFilter&)>;

    // A world has one authoritative graph and one independent graph per client.
    // Only ObjectState crosses the boundary. A new lifetime always gets a new Node.
    enum class CombatAction : std::uint8_t
    {
        Attack,
        Cast,
        Enchantment,
        BeginAttack,
        ReleaseAttack,
        CancelAttack
    };

    struct CombatRequest
    {
        std::uint32_t mSequence = 0;
        CombatAction mAction{};
        std::string mSource;
    };

    struct Destination;
    class InventorySystem;
    class World
    {
    public:
        explicit World(bool authority = true)
            : mAuthority(authority)
        {
        }

        // CLIENT pause handles share a lifetime within this replica and never replicate.
        struct SimulationPause {};
        std::weak_ptr<SimulationPause> mPause;
        // Local presentation only. Never publish these values as simulation attributes.
        struct RenderTime
        {
            double mGameSeconds;
            double mSimulationSeconds;
        };
        std::optional<RenderTime> mRenderTime;
        Replication mReplication{ *this };
        // CLIENT must also hide placements already supplied by local content.
        std::set<std::uint32_t> mSuppressedPlacements;
        InventorySystem* mInventorySystem = nullptr;
        float mActivationDistance = 192;
        std::function<float(const ObjectPtr&, const ObjectPtr&)> mReachBonus;
        float interactionReach(const ObjectState& actor, const ObjectState& target) const;
        float mDoorSwingSeconds = 1;
        std::string mPhysicsCell;
        Physics::Cast mCast;
        ClientRaycast mClientRaycast;
        // Only placements without an object need separate storage. Once materialized,
        // their ordinary object attributes own the state, including during suspension.
        std::map<std::uint32_t, ActorLife> mPendingActorLife;
        bool setActorLife(std::uint32_t id, const ActorLife& life, const ObjectPtr& viewer = {});
        std::function<bool(std::uint32_t, bool)> mSetPlacementEnabled;
        std::function<ObjectPtr(std::string_view)> mResolvePlacement;
        std::map<std::string, std::weak_ptr<Node>, std::less<>> mDormantReferences;
        std::function<std::optional<ReferenceSnapshot>(std::uint32_t)> mReadPlacement;
        std::function<std::vector<std::uint32_t>(std::string_view)> mPlacementsForRecord;
        std::optional<ReferenceSnapshot> lookupReference(std::string_view id, const ObjectPtr& viewer) const;
        std::function<std::optional<Physics::Hit>(const ObjectPtr&, Point, Point)> mInteractionRay;
        std::function<void(const ObjectState&)> mDisabledChanged;
        std::map<std::string, Physics::Cast, std::less<>> mCellCasts;
        Physics::BodyFilter collisionFilter(const ObjectPtr& actor) const;
        Physics::Cast actorCast(const ObjectPtr& actor, std::string_view cell) const;
        const Physics::Cast& castFor(std::string_view cell) const
        {
            const auto it = mCellCasts.find(cell);
            return it == mCellCasts.end() ? mCast : it->second;
        }
        std::function<bool(const ObjectPtr&, const Destination&)> mTravel;
        std::function<bool(const ObjectState&)> mHasLinkedPathPoints;
        std::function<bool(const ObjectState&, bool)> mSetLinkedPathPoints;
        std::function<bool(const std::string&, const Physics::Query&)> mTriggerOverlap;
        std::function<std::optional<Destination>(std::string_view, std::string_view)> mMarkerPlacement;
        using ExecuteInventory = std::function<bool(std::string_view actor, const InventoryRequest&, bool privileged)>;
        ExecuteInventory mExecuteInventory;
        struct EquipmentChange
        {
            ObjectPtr mActor;
            ObjectPtr mItem;
            std::string mSlot;
            InventoryAction mAction;
        };
        enum class EquipmentDecision
        {
            Allow,
            Deny,
            Handled
        };
        std::function<EquipmentDecision(const EquipmentChange&)> mEquipmentRequested;
        std::function<void(const EquipmentChange&)> mEquipmentChanged;
        // Called after all stacks in a pickup or transfer have committed.
        std::function<void(const ObjectPtr&, const ObjectPtr&, const ObjectPtr&, const ObjectState&, unsigned)> mItemTaken;
        std::function<double(const ObjectPtr&, const std::string&)> mReadGlobal;
        std::function<void(ObjectState&, const ObjectPtr&)> mProjectViewerData;
        std::function<ObjectPtr(const ObjectPtr&, std::string_view, std::string_view, Destination&)> mMarkerContainer;
        struct VoiceLine
        {
            std::string mPath;
            std::string mSubtitle;
        };
        std::function<VoiceLine(const ObjectPtr&, const ObjectPtr&, std::string_view, int)> mVoice;
        std::map<std::string, std::string> mRequestedConversations;
        bool mInventoryDirty = false;
        bool mNativeItemUse = false;
        bool mNewGame = false;
        std::function<bool(const ObjectPtr&, const ObjectPtr&)> mScriptActivation;
        std::function<void(const ObjectPtr&, const InteractionChoice&)> mScriptResponse;
        std::uint32_t mNextInventoryRequest = 0;
        // A game rule returns the selected action (Use may resolve to Equip) or rejects it.
        struct InventoryDecision
        {
            InventoryAction mAction;
            std::optional<Point> mDropPosition;
            bool mEquipOne = false;
            bool mUseInPlace = false;
        };
        std::function<std::optional<InventoryDecision>(
            const ObjectPtr&, const InventoryRequest&, const ObjectPtr&, const ObjectPtr&)>
            mInventoryRule;
        struct Load
        {
            float mCapacity;
            float mEncumbrance;
        };
        std::function<Load(const ObjectPtr&, double)> mCalculateLoad;
        std::function<void(const std::string&, std::string_view)> mActorAttributeChanged;

        // A policy can intercept the default pickup before staging, then observe committed changes.
        std::function<bool(const ObjectPtr&, const ObjectPtr&)> mInterceptPickup;
        std::function<bool(const ObjectPtr&, const ObjectPtr&, InventoryAction)> mAllowAcquisition;
        std::function<void(const ObjectPtr&, const InventoryTransaction&)> mAfterInventory;
        std::function<std::set<std::string>(const ObjectPtr&, const std::string&)> mEquipmentCoverage;
        std::set<std::string> equipmentCoverage(const ObjectPtr& item, const std::string& slot) const;
        bool mInitializingInventory = false;
        std::function<void(double)> mSimulate;
        std::function<void()> mUpdateRegions;
        // Authored actors wait for collision in their cell. An unloaded cell may still have pending actors.
        std::set<std::string> mPendingInventories;
        std::set<std::string> mPendingPlacements;
        std::function<void()> mPlaceActors;
        std::function<bool(std::string_view)> mHasCell;
        std::function<bool(std::string_view, bool)> mPinCell;
        // Movement rules are shared by players and simulated actors. Models override only the hull dimensions.
        Physics::CharacterSettings mCharacterSettings;
        std::optional<Physics::DynamicsSettings> mDynamics;
        std::function<Physics::ActorBounds(const ObjectState&, const RecordCatalog*)> mActorBounds;
        std::function<Physics::Point(std::string_view)> mCollisionHalfExtents;
        Physics::CharacterSettings characterSettings(const ObjectState& actor) const;
        std::function<std::shared_ptr<const Navigation::Navigator>(std::string_view, Physics::ActorBounds)> mNavigation;
        std::set<std::string> mActiveCells;
        struct Crossing
        {
            ObjectPtr mLeader;
            ObjectPtr mOrigin;
            Point mPosition;
        };
        std::vector<Crossing> mCrossings;
        // Deliver accepted physics steps after movement, outside any nested script calls.
        struct AirborneStep
        {
            ObjectPtr mActor;
            std::uint32_t mTravelSequence;
            float mVerticalDelta;
            float mSeconds;
            bool mWasGrounded;
            bool mGrounded;
            bool mLaunched;
        };
        std::vector<AirborneStep> mAirborneSteps;
        std::vector<std::string> mAnimationMarkers;
        bool mSimulationDirty = false;
        bool mAutosaveRequested = false;
        bool mAdvancingTime = false;
        std::function<void(double)> mPausedStep;
        std::uint32_t mNextCombatRequest = 0;
        std::deque<CombatRequest> mCombatRequests;
        std::vector<std::pair<ObjectPtr, CombatRequest>> mCombatInputs;
        std::vector<std::pair<ObjectPtr, std::string>> mConsumables;
        std::vector<std::string> mSpells;
        std::string mSelectedMagic;
        bool mSelectedItem = false;
        bool mCombatEnabled = false;
        std::optional<CombatRequest> mPredictedAttack;

        struct AnimationKeys
        {
            std::map<std::string, std::map<std::string, float>> mGroups;
            std::vector<std::pair<float, std::string>> mEvents;
            std::function<float(std::string_view, float, float)> mVelocity;
            std::function<std::optional<Point>(float, std::string_view, std::string_view, std::string_view,
                std::string_view, float)> mSampleAttachment;
        };
        std::function<AnimationKeys(std::string_view)> mLoadAnimationKeys;
        std::map<std::string, AnimationKeys> mAnimationKeys;
        std::function<bool(const ObjectState&, std::string_view, bool)> mPlaySequence;
        std::function<bool(std::string_view)> mTimePassage;
        std::function<bool(std::string_view)> mRestAction;
        std::function<bool(const ObjectPtr&, const ObjectPtr&)> mCanInteract;
        std::function<bool(const ObjectPtr&, const ObjectPtr&, std::string_view)> mInteractionRule;
        bool allowsActivation(const ObjectPtr& player, const ObjectPtr& target, std::string_view action) const;
        std::optional<InteractionChoice> mChoice;
        std::optional<std::uint32_t> mFinishedSpeech;
        std::function<std::optional<Interaction>(const ObjectPtr&, const ObjectPtr&, InteractionInput)> mInteract;
        std::deque<InventoryRequest> mInventoryRequests;
        std::deque<InventoryResult> mInventoryResults;
        double totalWeight(std::string_view inventory) const;
        ObjectPtr equipped(std::string_view actor, std::string_view slot) const;
        void refresh(std::string_view id);

        std::shared_ptr<const RecordCatalog> mRecords;
        Persistence::Value::Map mWorldPages;
        std::map<std::string, ObjectPtr> mDynamicRecords;
        ObjectPtr record(std::string_view key, std::string_view collection = {}) const;
        ObjectPtr record(const RecordDefinition& definition) const;

        bool authority() const { return mAuthority; }
        const auto& actors() const { return mActors; }
        const auto& objects() const { return mObjects; }
        ObjectPtr resolve(std::string_view id) const;
        ObjectPtr find(std::string_view id) const;
        ObjectPtr put(ObjectState state, bool updateItemProperties = false);
        void updateActorMotion(const ObjectPtr& actor, Point position, float yaw, Point inertia,
            const Physics::RecoveryState& recovery, bool grounded);
        void remove(std::string_view id);
        void setAttribute(const ObjectPtr& object, std::string name, std::optional<Value> value, bool replicate);
        void setOpen(const ObjectPtr& object, bool open);
        void setDoorWriter(std::function<void(const ObjectState&, bool)> writer) { mDoorWriter = std::move(writer); }

        using Send = std::function<void(const ObjectState&, bool removed)>;
        void sendChanges(const Send& send);
        void apply(const ObjectState& state, bool removed);
        void addPlayer(std::string player, std::string character, std::string actor, std::string name);
        void removePlayer(std::string_view player);
        ObjectPtr playerFor(std::string_view character) const;

        struct Event
        {
            enum class Type
            {
                Added,
                Removed,
                Property,
                Consumed,
                InteractionEnded,
                Attribute
            };
            Type mType;
            ObjectPtr mObject;
            std::string mKey;
            ObjectPtr mItem;
        };

        // Game-specific data stays on SERVER. It isn't part of an object snapshot.
        std::map<std::string, Value, std::less<>> mGameSettings;
        bool mEvaluating = false;

        void invalidateStats(const ObjectPtr& actor);
        void consumed(const ObjectPtr& actor, std::string_view record) { notify(Event::Type::Consumed, actor, record); }
        // Each CLIENT scope consumes its own notifications from the same replica.
        struct Inbox
        {
            std::vector<Event> mEvents;
            std::deque<RemoteMessage> mRemoteEvents;
            std::deque<ActivationEvent> mActivations;
            std::function<void(std::string_view, ActivationDecision, ActivationFailure)> mActivationResolved;
            std::function<void(const ObjectPtr&)> mTravelStarting;
            std::deque<InventoryTransaction> mTransactions;
            std::deque<InventoryResult> mResults;
        };
        std::shared_ptr<Inbox> observe();
        std::optional<ActivationIntent> mRequestedActivation;
        void activationResolved(std::string_view target, ActivationDecision decision, ActivationFailure failure);
        void travelStarting(const ObjectPtr& target);
        void deliver(const RemoteMessage& message);
        void activated(const ObjectState& target, std::string actor, std::string action, Point position);
        std::vector<ActivationEvent> mOutgoingActivations;
        std::vector<InventoryTransaction> mOutgoingTransactions;
        void reportTransaction(InventoryTransaction event, bool serverOnly = false);
        void reportResult(InventoryResult result);

    private:
        void itemEvent(const ObjectPtr& item, std::string_view parent, bool added);
        void changed(const ObjectPtr& object);
        void notify(Event::Type type, const ObjectPtr& object, std::string_view key = {});

        mutable std::map<const RecordDefinition*, ObjectPtr> mRecordHandles;
        bool mAuthority;
        std::vector<std::weak_ptr<Inbox>> mObservers;
        std::map<std::string, ObjectPtr, std::less<>> mObjects;
        std::map<std::string, ObjectPtr, std::less<>> mActors;
        std::vector<ObjectPtr> mChanges;
        std::function<void(const ObjectState&, bool)> mDoorWriter;
    };

    // Validators can read the world, but cannot modify it while deciding a request.
    class WorldEvaluation
    {
    public:
        explicit WorldEvaluation(World& world)
            : mWorld(world)
            , mPrevious(world.mEvaluating)
        {
            mWorld.mEvaluating = true;
        }

        ~WorldEvaluation() { mWorld.mEvaluating = mPrevious; }

        WorldEvaluation(const WorldEvaluation&) = delete;
        WorldEvaluation& operator=(const WorldEvaluation&) = delete;

    private:
        World& mWorld;
        bool mPrevious;
    };
}

#endif
