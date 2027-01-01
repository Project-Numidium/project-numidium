#ifndef NUMIDIUM_COMPONENTS_LUAV2_WORLDBINDINGS_H
#define NUMIDIUM_COMPONENTS_LUAV2_WORLDBINDINGS_H

#include "runtime.hpp"
#include "signal.hpp"
#include "world.hpp"

namespace Navigation
{
    class TileQueue;
}

namespace LuaV2
{
    class WorldBindings
    {
    public:
        WorldBindings(Runtime& runtime, std::shared_ptr<World> world);
        ~WorldBindings();
        void registerServices(Role role, std::string_view localPlayer);
        void registerGame(lua_State* lua, const Bundle& scripts);
        void registerGameRecords(lua_State* lua, const Bundle& scripts);
        void dispatch();
        RuntimeSignal& playerAdded() { return mJoined; }

        void pushMorrowindActor(lua_State* lua, const ObjectPtr& actor);
        // The renderer supplies this capability only to a live CLIENT world.
        std::function<void(lua_State*, const ObjectPtr&)> mPushAnimator;
        std::function<int(lua_State*, const ObjectState&)> mPushBounds;
        std::function<int(lua_State*, const ObjectState&)> mPushRenderInfo;
        ObjectPtr mFocus;
        RuntimeSignal mSelectedMagicChanged;
        RuntimeSignal mFocusChanged;
        void setFocus(const ObjectPtr& target);
        std::map<std::string, RuntimeSignal> mRemoteSignals;
        void dispatchRemote(const RemoteMessage& message);
        RuntimeSignal mCharacterDied;
        RuntimeSignal mInteractionEnded;
        RuntimeSignal mActivated;
        RuntimeSignal mActivationResolved;
        void resolveActivation(std::string_view target, ActivationDecision decision, ActivationFailure failure);
        RuntimeSignal mActivationRejected;
        void reportActivationRejection(const ObjectPtr& target, std::string_view reason);
        RuntimeSignal mTravelStarting;
        void dispatchActivation(const ActivationEvent& event);
        RuntimeSignal mInventoryCommitted;
        RuntimeSignal mItemsAcquired;
        void dispatchInventoryTransaction(const InventoryTransaction& event);
        RuntimeSignal mInventoryResolved;
        RuntimeSignal mInventoryOpened;
        std::string mLocalPlayer;
        RuntimeSignal mItemConsumed;
        RuntimeSignal mItemTaken;
        std::map<std::string, std::string, std::less<>> mItemProperties;
        LuaUtil::Binding::RegistryRef mCoverage;
        RuntimeSignal mEquipmentRequested;
        RuntimeSignal mEquipmentChanged;
        LuaUtil::Binding::RegistryRef mCrime;
        LuaUtil::Binding::RegistryRef mTime;
        LuaUtil::Binding::RegistryRef mRest;
        LuaUtil::Binding::RegistryRef mPersistenceService;
        LuaUtil::Binding::RegistryRef mReplicationService;
        LuaUtil::Binding::RegistryRef mInventoryService;
        LuaUtil::Binding::RegistryRef mInitializeInventory;
        LuaUtil::Binding::RegistryRef mDecideInventory;
        LuaUtil::Binding::RegistryRef mCapacity;
        float reachBonus(const ObjectPtr& actor, const ObjectPtr& target = {});
        float itemReachFor(const ObjectPtr& actor);
        LuaUtil::Binding::RegistryRef mReachBonus;
        LuaUtil::Binding::RegistryRef mCanInteract;
        LuaUtil::Binding::RegistryRef mInteractionRule;
        LuaUtil::Binding::RegistryRef mInteract;
        LuaUtil::Binding::RegistryRef mDialogueEngine;
        LuaUtil::Binding::RegistryRef mRegisterDialogue;
        LuaUtil::Binding::RegistryRef mSelectVoice;
        // Rebuilt by Active() before each movement pass.
        std::map<std::string, std::vector<ObjectPtr>> mCellActors;
        std::set<ObjectPtr> mMovedActors;
        std::unique_ptr<Navigation::TileQueue> mNavigationTiles;
        LuaUtil::Binding::RegistryRef mPlacementRule;
        LuaUtil::Binding::RegistryRef mStepSimulation;
        // Trusted session modules supply read-only component views on both peers.
        LuaUtil::Binding::RegistryRef mObjectFactory;
        LuaUtil::Binding::RegistryRef mObjectActions;
        void pushGameProperty(lua_State* lua, const ObjectPtr& node, std::string_view key);
        LuaUtil::Binding::RegistryRef mStepCombat;
        LuaUtil::Binding::RegistryRef mChangeStat;
        void pushStat(lua_State* lua, const ObjectPtr& actor, std::string_view name);
        void watchStat(lua_State* lua, const ObjectPtr& actor, const std::string& name);
        World& world() { return *mWorld; }
        void push(lua_State* lua, const ObjectPtr& object);
        void pushList(lua_State* lua, Kind kind, std::string_view parent = {});
        RuntimeSignal& signal(const ObjectPtr& object, bool attribute, std::string_view key);

    private:
        struct Handle
        {
            LuaUtil::Binding::RegistryRef mValue;
            LuaUtil::Binding::RegistryRef mMorrowind;
            LuaUtil::Binding::RegistryRef mGameView;
            std::map<std::string, LuaUtil::Binding::RegistryRef, std::less<>> mStats;
            std::map<std::string, std::function<bool()>> mStatChanges;
            std::map<std::pair<bool, std::string>, RuntimeSignal*> mSignals;
        };
        Runtime& mRuntime;
        std::shared_ptr<World> mWorld;
        std::shared_ptr<World::Inbox> mInbox;
        std::map<const Node*, Handle> mHandles;
        RuntimeSignal mAdded;
        RuntimeSignal mRemoved;
        RuntimeSignal mJoined;
        RuntimeSignal mLeft;
    };

    ObjectPtr checkObject(lua_State* lua, int index, WorldBindings& view);
    void registerObject(lua_State* lua);
}

#endif
