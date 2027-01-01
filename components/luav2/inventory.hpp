#ifndef NUMIDIUM_COMPONENTS_LUAV2_INVENTORY_H
#define NUMIDIUM_COMPONENTS_LUAV2_INVENTORY_H

#include "world.hpp"

#include <random>
#include <set>

namespace LuaV2
{
    struct Contents
    {
        struct Entry
        {
            std::string mRecord;
            std::uint32_t mCount;
            unsigned mLevel = 1;
        };
        std::vector<Entry> mEntries;
        bool mLeveled = false;
        bool mEach = false;
        bool mAllLevels = false;
        unsigned mChanceNone = 0;
    };

    struct Destination
    {
        std::string mCell;
        Point mPosition;
        float mYaw = 0;
        bool mTryAnchor = false;
        bool mUseCellEntry = false;
    };

    struct SpellOffer
    {
        std::string mName;
        int mCost;
    };

    struct Merchant
    {
        int mGold = 0;
        std::set<std::string> mSpells;
        std::vector<Destination> mTravel;
        std::map<std::string, int> mSkills;
        std::map<std::string, int> mAttributes;
        std::map<std::string, unsigned> mRestock;
    };

    struct RecordDraft
    {
        std::string mCollection;
        std::string mSource;
        Attributes mFields;
        std::vector<Attributes> mEffects;
        std::string mId;
    };

    struct CraftRequest
    {
        std::string_view mAction;
        ObjectPtr mActor;
        ObjectPtr mVendor;
        ObjectPtr mTool;
        ObjectPtr mFirst;
        std::vector<ObjectPtr> mInputs;
        bool mEmptyTool = false;
        std::uint32_t mRevision;
        int mPrice;
        int mAmount;
        std::optional<RecordDraft> mProduct;
        std::optional<RecordDraft> mEnchantment;
        bool mFailed = false;
        float mCharge = 0;
        std::uint32_t mAttempts = 0;
    };

    struct MagicEffect
    {
        std::string mId;
        std::string mStat;
        int mRange = 0;
        int mArea = 0;
        int mDuration = 0;
        int mMin = 0;
        int mMax = 0;
    };

    struct MagicSource
    {
        int mType = 0;
        int mCost = 0;
        std::vector<MagicEffect> mEffects;
    };

    struct InventoryCatalog
    {
        std::map<std::string, ObjectState> mRecords;
        std::map<std::string, Contents> mContents;
        // Stacks with independent script state must retain their identity across transfers.
        std::set<std::string> mDistinctRecords;
        std::map<std::string, Attributes> mCombatStats;
        std::map<std::string, MagicSource> mMagic;
        std::map<std::string, Attributes> mEffects;
        std::map<std::string, double> mSkillUse;
        std::vector<ObjectState> mPlaced;
        std::map<std::string, Merchant> mActors;
        std::map<std::string, SpellOffer> mSpells;
        std::map<std::string, int> mEnchantmentCharges;
        std::map<std::string, std::string> mEnchantments;
        std::map<std::string, int> mValues;
        std::map<std::string, std::string> mGoverningAttributes;
        std::vector<std::string> mSkillOrder;
        bool mTrainBaseSkills = false;
    };

    // A player can have a personal starting class instead of the shared player record.
    inline double baseStat(const ObjectPtr& actor, const std::string& id, double fallback)
    {
        const auto overrides = actor->mMechanics.find("BaseStats");
        if (overrides != actor->mMechanics.end() && overrides->second.contains(id))
            return std::get<double>(overrides->second.at(id));
        const auto selected = actor->mMechanics.find("MWClass");
        if (selected != actor->mMechanics.end() && selected->second.contains(id))
            if (const auto* value = std::get_if<double>(&selected->second.at(id)))
                return *value;
        return fallback;
    }

    class InventorySystem
    {
    public:
        InventorySystem(World& world, const InventoryCatalog& catalog);
        ObjectPtr place(ObjectState state);
        void addActor(const std::string& actor, const std::string& record, bool resolve);
        void leave(const std::string& actor);
        void checkAccess();
        std::function<bool(const ObjectState&, const ObjectState&, const InteractionFocus&)> mInReach;
        std::function<void(ObjectState&)> mAlignPlacement;
        std::function<bool(Point, Point, std::uint32_t)> mLineOfSight;
        std::function<bool(const ObjectState&, Point, Point, std::uint32_t)> mCellLineOfSight;
        const ObjectState& prototype(const std::string& id) const { return catalog().mRecords.at(id); }
        bool isItemRecord(const std::string& id) const
        {
            auto it = catalog().mRecords.find(id);
            return it != catalog().mRecords.end() && it->second.mStack.has_value();
        }
        bool canSee(std::string_view actor, const ObjectState& state) const;
        bool execute(std::string_view actor, const InventoryRequest& request, bool privileged);
        ObjectPtr createItem(const ObjectPtr& actor, const InventoryRequest& request, ItemStack stack,
            Attributes properties = {});
        bool takeAfterReading(std::string_view actor, const InventoryRequest& request);
        std::function<bool(const ObjectPtr&, const InventoryRequest&)> mReadItem;
        void restore(ObjectState state, Attributes privateData = {});
        void resolve(const ObjectPtr& inventory, unsigned level);
        void updateLoad(const std::string& actor);
        const InventoryCatalog& catalog() const { return mExtendedCatalog ? *mExtendedCatalog : mCatalog; }
        ObjectPtr createRecord(std::string_view id, const RecordDefinition& source, const Attributes& fields,
            std::uint32_t revision = 1);
        ObjectState prepareRecord(RecordDraft draft, bool generated = false, const ObjectState* dependency = nullptr);
        ObjectState restoreRecord(RecordDraft draft, bool generated, bool editable, std::uint32_t revision);
        ObjectPtr publishRecord(ObjectState state);
        void updateRecord(const ObjectPtr& record, const Attributes& fields);
        bool craft(const CraftRequest& request);
        bool knowsSpell(const ObjectPtr& bag, const std::string& spell) const;
        std::vector<std::string> spellbook(const ObjectPtr& bag) const;
        // SERVER transfers for scripted restitution, seizure and payment. A null recipient removes the stack.
        struct Transfer
        {
            ObjectPtr mItem;
            ObjectPtr mRecipient;
            unsigned mCount;
        };
        bool transfer(const ObjectPtr& actor, const std::vector<Transfer>& transfers,
            const ObjectPtr& vendor = {}, int price = 0);
        bool spend(const ObjectPtr& item, int wear, int charge, bool consume, int maximum = -1);
        int maxCharge(const ObjectPtr& item) const;

        std::function<bool(const ObjectPtr&, const ObjectPtr&)> mUseTool;
        void applyTraining(const ObjectPtr& actor) const;
        void prepareMerchant(const ObjectPtr& target);
        bool exchange(const ObjectPtr& actor, const ObjectPtr& merchant, std::uint32_t revision,
            int price, std::string_view action, std::string_view subject);
        auto& nextRecordId() { return mNextRecord; }
        auto& nextId() { return mNextId; }

    private:
        struct Transaction
        {
            std::vector<std::pair<ObjectState, Attributes>> mWrites;
            std::vector<std::pair<ObjectPtr, std::string>> mSplits;
            std::vector<std::string> mRemovals;
            std::vector<ObjectPtr> mMergeTargets;
            std::set<std::string> mTouched;
            struct Acquisition
            {
                std::string mId;
                ObjectPtr mHolder;
                ObjectState mOriginal;
                unsigned mCount;
            };
            std::vector<Acquisition> mTaken;
            std::vector<InventoryEntry> mEntries;
            std::vector<World::EquipmentChange> mEquipmentChanges;
            bool mSplitForEquip = false;
            bool mCrafting = false;
            bool mReading = false;
            bool mUseInPlace = false;
        };
        bool stagePayment(Transaction& transaction, const ObjectPtr& customer, const ObjectPtr& merchant, int price);
        bool executeRequest(std::string_view actor, const InventoryRequest& request, bool privileged, bool taking,
            ActivationFailure& failure);
        bool stage(Transaction& transaction, const ObjectPtr& actor, const ObjectPtr& item,
            const ObjectPtr& destination, const InventoryRequest& request, bool taking,
            ActivationFailure& failure);
        bool canMerge(const ObjectState& incoming, const ObjectPtr& source, const ObjectState& target,
            const Attributes& data) const;
        bool mergeTransfer(Transaction& transaction, const ObjectState& incoming, const ObjectPtr& source);
        void commit(Transaction& transaction, InventoryTransaction* event = nullptr);
        bool inReach(const ObjectState& actor, const ObjectState& target, const InteractionFocus& focus = {}) const;
        void view(const std::string& actor, std::string inventory);
        struct InventoryRoll;
        void addContents(const std::string& record, unsigned level, std::uint32_t count, unsigned depth,
            InventoryRoll& roll);
        void addRecord(const ObjectState& state);
        std::string allocateId();
        World& mWorld;
        void applyRecord(ObjectState state);
        const InventoryCatalog& mCatalog;
        std::unique_ptr<InventoryCatalog> mExtendedCatalog;
        std::map<std::string, std::string, std::less<>> mViews;
        std::mt19937 mRandom{ std::random_device{}() };
        std::uint64_t mNextId = 1;
        std::uint64_t mNextRecord = 1;
    };
}
#endif
