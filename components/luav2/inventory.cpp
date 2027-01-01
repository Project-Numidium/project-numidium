#include "inventory.hpp"
#include "sessionrules.hpp"

#include <components/debug/debuglog.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace LuaV2
{
    using Action = InventoryAction;

    InventorySystem::InventorySystem(World& world, const InventoryCatalog& catalog)
        : mWorld(world)
        , mCatalog(catalog)
    {
        for (const auto& state : catalog.mPlaced)
            place(state);
    }

    ObjectPtr InventorySystem::place(ObjectState state)
    {
        addRecord(state);
        if (state.mKind == Kind::NPC || state.mKind == Kind::Creature)
            mWorld.mPendingPlacements.insert(state.mId);
        const auto node = mWorld.put(std::move(state));
        if (!node->mState.mStack && node->mState.mKind != Kind::Activator)
            addActor(node->mState.mId, node->mState.mRecord, false);
        return node;
    }

    void InventorySystem::addRecord(const ObjectState& state)
    {
        if (!state.mRecord.empty() && !mWorld.find(state.mRecord))
        {
            ObjectState record{ .mId = state.mRecord, .mKind = Kind::Record, .mName = state.mName, .mModel = state.mModel };
            if (state.mStack && state.mStack->mLegacy.mType >= 0)
                record.mAttributes["Type"] = double(state.mStack->mLegacy.mType);
            if (const auto value = catalog().mValues.find(state.mRecord); value != catalog().mValues.end())
                record.mAttributes["Value"] = double(value->second);
            if (isItemRecord(state.mRecord))
                record.mAttributes["Health"] = double(prototype(state.mRecord).mStack->mLegacy.mCondition);
            mWorld.put(std::move(record));
        }
    }

    void InventorySystem::restore(ObjectState state, Attributes privateData)
    {
        if (state.mStack)
            addRecord(state);
        mWorld.put(std::move(state))->mPrivate = std::move(privateData);
    }

    void InventorySystem::addActor(const std::string& actor, const std::string& record, bool initialize)
    {
        const auto owner = mWorld.find(actor);
        const auto inventory = mWorld.put({ .mId = "inventory:" + actor,
            .mKind = Kind::Inventory,
            .mParent = actor,
            .mRecord = record,
            .mCapacity = owner->mState.mCapacity });
        if (isA(owner->mState.mKind, "Actor"))
            mWorld.put({ .mId = "equipment:" + actor, .mKind = Kind::Equipment, .mParent = actor });
        const auto* rules = sessionRules(mWorld.mRecords);
        if (rules && !rules->mInventory.empty() && isA(owner->mState.mKind, "Actor"))
            mWorld.mPendingInventories.insert(actor);
        else if (initialize)
        {
            resolve(inventory, 1);
            updateLoad(actor);
        }
    }

    std::string InventorySystem::allocateId()
    {
        return "stack:" + std::to_string(mNextId++);
    }

    struct InventorySystem::InventoryRoll
    {
        int mBudget = 4096;
        std::vector<ObjectState> mItems;
        std::unordered_map<const ObjectState*, std::size_t> mStacks;
    };

    void InventorySystem::addContents(const std::string& record, unsigned level, std::uint32_t count, unsigned depth,
        InventoryRoll& roll)
    {
        if (depth > 32 || --roll.mBudget < 0)
            throw std::runtime_error("Invalid recursive or oversized inventory list");
        auto list = catalog().mContents.find(record);
        if (list == catalog().mContents.end())
        {
            const auto item = catalog().mRecords.find(record);
            if (item == catalog().mRecords.end() || !item->second.mStack)
                return;
            // Roll each entry independently, then combine identical prototypes before
            // assigning stack IDs. Scripted items need independent script state.
            const auto& prototype = item->second;
            if (prototype.mStack->mLegacy.mScript.empty() && !catalog().mDistinctRecords.contains(record))
            {
                auto [it, inserted] = roll.mStacks.try_emplace(&prototype, roll.mItems.size());
                if (!inserted)
                {
                    auto& existing = roll.mItems[it->second].mStack->mCount;
                    if (static_cast<std::uint64_t>(existing) + count <= INT32_MAX)
                    {
                        existing += count;
                        return;
                    }
                    it->second = roll.mItems.size();
                }
            }
            auto& state = roll.mItems.emplace_back(prototype);
            state.mId = allocateId();
            state.mStack->mCount = count;
            return;
        }
        const auto& contents = list->second;
        if (!contents.mLeveled)
        {
            if (depth == 0)
                for (const auto& entry : contents.mEntries)
                    addContents(entry.mRecord, level, entry.mCount, depth + 1, roll);
            return;
        }
        unsigned best = 0;
        if (!contents.mAllLevels)
            for (const auto& entry : contents.mEntries)
                if (entry.mLevel <= level)
                    best = std::max(best, entry.mLevel);
        std::vector<const Contents::Entry*> choices;
        for (const auto& entry : contents.mEntries)
            if (entry.mLevel <= level && entry.mLevel >= best)
                choices.push_back(&entry);
        if (choices.empty())
            return;
        const unsigned rolls = contents.mEach ? count : 1;
        if (rolls > static_cast<unsigned>(roll.mBudget))
            throw std::runtime_error("Oversized inventory roll");
        for (unsigned i = 0; i < rolls; ++i)
        {
            if (std::uniform_int_distribution<unsigned>(0, 99)(mRandom) < contents.mChanceNone)
                continue;
            const auto index = std::uniform_int_distribution<std::size_t>(0, choices.size() - 1)(mRandom);
            const auto& entry = *choices[index];
            const auto units = std::uint64_t(entry.mCount) * (contents.mEach ? 1 : count);
            if (units > INT32_MAX)
                throw std::runtime_error("Oversized inventory entry");
            addContents(entry.mRecord, level, static_cast<std::uint32_t>(units), depth + 1, roll);
        }
    }

    void InventorySystem::resolve(const ObjectPtr& inventory, unsigned level)
    {
        auto state = inventory->mState;
        if (state.mResolved)
            return;
        InventoryRoll roll;
        addContents(state.mRecord, level, 1, 0, roll);
        state.mResolved = true;
        mWorld.put(std::move(state));
        for (auto& item : roll.mItems)
        {
            item.mParent = inventory->mState.mId;
            restore(std::move(item));
        }
    }

    void InventorySystem::updateLoad(const std::string& actor)
    {
        const auto owner = mWorld.find(actor);
        const auto inventory = mWorld.find("inventory:" + actor);
        if (!owner || !isA(owner->mState.mKind, "Actor") || !inventory || !mWorld.mCalculateLoad)
            return;
        auto state = inventory->mState;
        const auto result = mWorld.mCalculateLoad(owner, mWorld.totalWeight(state.mId));
        state.mCapacity = result.mCapacity;
        state.mEncumbrance = result.mEncumbrance;
        const double load = state.mEncumbrance / std::max(1.f, state.mCapacity);
        mWorld.put(std::move(state));
        mWorld.setAttribute(owner, "Encumbrance", load, true);
    }

    bool InventorySystem::inReach(const ObjectState& actor, const ObjectState& target, const InteractionFocus& focus) const
    {
        if (mInReach)
            return mInReach(actor, target, focus);
        const auto& a = actor.mPosition;
        const auto& b = target.mPosition;
        const float distance = mWorld.interactionReach(actor, target);
        if (!sharesSpace(actor.mParent, target.mParent)
            || std::hypot(a.mX - b.mX, a.mY - b.mY, a.mZ - b.mZ) > distance)
            return false;
        if (mCellLineOfSight)
            return mCellLineOfSight(actor, { a.mX, a.mY, a.mZ + 48 }, { b.mX, b.mY, b.mZ + 4 }, target.mNetworkId);
        if (!mLineOfSight)
            return true;
        const Point eyes{ a.mX, a.mY, a.mZ + 48 };
        return mLineOfSight(eyes, { b.mX, b.mY, b.mZ + 4 }, target.mNetworkId);
    }

    void InventorySystem::view(const std::string& actor, std::string inventory)
    {
        const auto previous = mViews.extract(actor);
        const auto refresh = [&](const std::string& id) {
            mWorld.refresh(id);
            for (const auto& [key, node] : mWorld.objects())
                if (node->mState.mParent == id)
                    mWorld.refresh(key);
        };
        if (previous)
            refresh(previous.mapped());
        if (!inventory.empty())
        {
            refresh(inventory);
            mViews.emplace(actor, std::move(inventory));
        }
    }

    bool InventorySystem::canSee(std::string_view actor, const ObjectState& state) const
    {
        if (!state.mStack && state.mKind != Kind::Inventory)
            return true;
        const auto& id = state.mStack ? state.mParent : state.mId;
        if (id.starts_with("cell:") || id == "inventory:" + std::string(actor))
            return true;
        const auto open = mViews.find(actor);
        return open != mViews.end() && open->second == id;
    }

    void InventorySystem::checkAccess()
    {
        for (auto it = mViews.begin(); it != mViews.end();)
        {
            const auto [actor, inventory] = *it++;
            const auto target = mWorld.find(inventory);
            const auto owner = target ? mWorld.find(target->mState.mParent) : nullptr;
            const auto player = mWorld.find(actor);
            if (!owner || !player || !mWorld.mReplication.interacts(player, owner)
                || !inReach(player->mState, owner->mState)
                || !mWorld.mInventoryRule(player, { Action::CheckAccess, owner->mState.mId }, owner, {}))
                view(actor, {});
        }
    }

    void InventorySystem::leave(const std::string& actor)
    {
        view(actor, {});
        const auto id = "inventory:" + actor;
        for (auto it = mWorld.objects().begin(); it != mWorld.objects().end();)
        {
            auto node = (it++)->second;
            if (node->mState.mParent == id)
                mWorld.remove(node->mState.mId);
        }
        mWorld.remove(id);
        mWorld.remove("equipment:" + actor);
    }

    bool InventorySystem::execute(std::string_view actorId, const InventoryRequest& request, bool privileged)
    {
        ActivationFailure failure = ActivationFailure::Unavailable;
        const bool applied = executeRequest(actorId, request, privileged, false, failure);
        if (!applied && !privileged && (request.mAction == Action::Pickup || request.mAction == Action::Open))
            Log(Debug::Verbose) << "Inventory activation " << request.mSequence << " target " << request.mTarget
                                << " rejected: " << failureName(failure);
        return applied;
    }

    ObjectPtr InventorySystem::createItem(const ObjectPtr& actor, const InventoryRequest& request, ItemStack stack,
        Attributes properties)
    {
        const auto& id = actor->mState.mId;
        const auto own = mWorld.find("inventory:" + id);
        if (!mWorld.authority() || mWorld.mEvaluating || !actor->mValid
            || (!isA(actor->mState.mKind, "Actor") && actor->mState.mKind != Kind::Container)
            || !own || own->mState.mRevision == UINT32_MAX || !request.mCount || request.mCount > INT32_MAX)
            return {};
        if (!own->mState.mResolved)
            resolve(own, 1);
        auto state = catalog().mRecords.at(request.mTarget);
        const auto key = allocateId();
        state.mId = key;
        state.mParent = own->mState.mId;
        state.mAttributes.merge(properties);
        if (state.mAttributes.size() > 96)
            throw std::invalid_argument("Too many stack properties");
        state.mStack = std::move(stack);
        state.mStack->mCount = request.mCount;
        restore(std::move(state));
        auto changed = own->mState;
        ++changed.mRevision;
        mWorld.put(std::move(changed));
        updateLoad(id);
        mWorld.reportTransaction({ id, Action::Create, request.mSequence, actor->mState.mPosition, true,
            { { request.mTarget, request.mCount, key, {}, {}, own->mState.mId } } });
        return mWorld.find(key);
    }

    bool InventorySystem::takeAfterReading(std::string_view actor, const InventoryRequest& request)
    {
        // Only the server can resume the original pickup. Recheck the stack, permissions and reach.
        ActivationFailure failure{};
        return request.mAction == Action::Pickup && executeRequest(actor, request, false, true, failure);
    }

    bool InventorySystem::executeRequest(
        std::string_view actorId, const InventoryRequest& request, bool privileged, bool taking, ActivationFailure& failure)
    {
        if (request.mAction > Action::Destroy || request.mCount > INT32_MAX)
            return false;
        const auto actor = mWorld.find(actorId);
        if (!actor || !isA(actor->mState.mKind, "Actor") || !mWorld.authority() || mWorld.mEvaluating
            || !mWorld.mInventoryRule || !request.mCount)
            return false;
        if (!privileged && actor->mState.mAttributes.contains("Dead") && actor->mState.mAttributes.at("Dead") == Value(true))
            return false;
        const auto& id = actor->mState.mId;
        const auto own = mWorld.find("inventory:" + id);
        // An MWScript grant can be the first access to an NPC's inventory.
        if (own && privileged && request.mAction == Action::Create && !own->mState.mResolved)
            resolve(own, 1);
        if (!own || !own->mState.mResolved)
            return false;
        const auto& bag = own->mState.mId;
        auto action = request.mAction;
        if (action == Action::Close)
        {
            view(id, {});
            return true;
        }
        if (!privileged && (action == Action::Create || action == Action::Destroy))
            return false;

        auto target = mWorld.find(request.mTarget);
        auto destination = mWorld.find(request.mDestination);
        failure = ActivationFailure::Permission;
        if (!privileged && ((target && !mWorld.mReplication.interacts(actor, target))
                || (destination && !mWorld.mReplication.interacts(actor, destination))))
            return false;
        if (action == Action::Create)
        {
            const auto record = catalog().mRecords.find(request.mTarget);
            if (record == catalog().mRecords.end() || !record->second.mStack)
                return false;
            return createItem(actor, request, *record->second.mStack) != nullptr;
        }
        failure = target ? ActivationFailure::Stale : ActivationFailure::Unavailable;
        if (!target || target->mState.mRevision != request.mRevision
            || (!request.mDestination.empty()
                && (!destination || destination->mState.mRevision != request.mDestinationRevision)))
            return false;

        if (!privileged && (action == Action::Pickup || action == Action::Open))
        {
            const auto player = mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
            if (player && !mWorld.allowsActivation(player, target, action == Action::Pickup ? "Pickup" : "Open"))
            {
                failure = ActivationFailure::Interaction;
                return false;
            }
        }

        failure = ActivationFailure::Unavailable;
        if (action == Action::Open)
        {
            const auto inventory = mWorld.find("inventory:" + request.mTarget);
            if (!inventory || target == actor || target->mState.mKind == Kind::Actor)
                return false;
            failure = ActivationFailure::Reach;
            if (!inReach(actor->mState, target->mState, request.mFocus))
                return false;
            failure = ActivationFailure::Rules;
            if (!mWorld.mInventoryRule(actor, request, target, {}))
                return false;
            if (target->mState.mAttributes.contains("Scripted")
                && target->mState.mAttributes.at("Scripted") == Value(true))
            {
                const auto player = mWorld.find("player:" + std::to_string(actor->mState.mNetworkId));
                if (!player || (mWorld.mScriptActivation ? mWorld.mScriptActivation(player, target)
                        : !mWorld.mInterceptPickup || mWorld.mInterceptPickup(actor, target))
                    || !target->mValid)
                    return false;
            }
            unsigned level = 1;
            if (auto found = actor->mState.mAttributes.find("Level"); found != actor->mState.mAttributes.end())
                if (const auto* number = std::get_if<double>(&found->second))
                    level = static_cast<unsigned>(std::clamp(*number, 1., 65535.));
            resolve(inventory, level);
            view(id, inventory->mState.mId);
            return true;
        }

        if (destination && !canSee(id, destination->mState))
            return false;
        if (const auto open = mViews.find(id); open != mViews.end())
        {
            const auto inventory = mWorld.find(open->second);
            const auto holder = inventory ? mWorld.find(inventory->mState.mParent) : nullptr;
            if (!holder || !mWorld.mReplication.interacts(actor, holder) || !inReach(actor->mState, holder->mState))
                view(id, {});
        }

        // Validate every participating stack before making the first change.
        std::vector<ObjectPtr> items;
        if (action == Action::TakeAll)
        {
            if (target == own || target->mState.mKind != Kind::Inventory || !canSee(id, target->mState))
                return false;
            for (const auto& [key, item] : mWorld.objects())
                if (item->mState.mParent == request.mTarget && item->mState.mStack
                    && (privileged || mWorld.mReplication.interacts(actor, item)))
                    items.push_back(item);
        }
        else
            items.push_back(target);
        if (items.empty())
            return false;

        Transaction transaction;
        if (action == Action::TakeAll || (action == Action::Transfer && destination))
        {
            // Scan once per transaction, even when taking an entire container.
            const auto& recipient = action == Action::TakeAll ? bag : request.mDestination;
            for (const auto& [key, node] : mWorld.objects())
                if (node->mState.mParent == recipient && node->mState.mStack
                    && (action == Action::TakeAll || node->mState.mRecord == target->mState.mRecord))
                    transaction.mMergeTargets.push_back(node);
        }
        for (const auto& item : items)
            if (!stage(transaction, actor, item, destination, request, taking, failure))
                return false;
        if (transaction.mUseInPlace)
        {
            // Publish the validated use to server scripts without consuming or re-equipping the stack.
            mWorld.reportTransaction({ id, action, request.mSequence, actor->mState.mPosition, false,
                std::move(transaction.mEntries) }, true);
            return true;
        }
        if (transaction.mReading)
            return mReadItem && mReadItem(actor, request);
        if (transaction.mCrafting)
            return mUseTool && mUseTool(actor, target);
        for (const auto& taken : transaction.mTaken)
            if (!taken.mOriginal.mStack->mLegacy.mScript.empty()
                && (!mWorld.mAllowAcquisition || !mWorld.mAllowAcquisition(actor, target, action)))
                return false;
        // Resolve Use first. Invalid slots and stale stacks must never trigger script requests.
        const bool equipping = !transaction.mEquipmentChanges.empty()
            && transaction.mEquipmentChanges.back().mAction == Action::Equip;
        if (!transaction.mEquipmentChanges.empty() && mWorld.mEquipmentRequested)
        {
            WorldEvaluation evaluating(mWorld);
            for (const auto& change : transaction.mEquipmentChanges)
            {
                const auto decision = mWorld.mEquipmentRequested(change);
                if (decision != World::EquipmentDecision::Allow)
                    return decision == World::EquipmentDecision::Handled && change.mItem == target
                        && action != Action::Transfer && action != Action::TakeAll;
            }
        }

        if (transaction.mSplitForEquip)
        {
            // Keep the requested identity on the equipped unit. Allocate the remainder only
            // after both equipment changes have been authorized, including scripted vetoes.
            auto remainder = target->mState;
            remainder.mId = allocateId();
            remainder.mNetworkId = 0;
            --remainder.mStack->mCount;
            if (mWorld.mReplication.policy(target->mState))
                transaction.mSplits.emplace_back(target, remainder.mId);
            transaction.mWrites.emplace_back(std::move(remainder), target->mPrivate);
        }

        // Capture before commit moves split stacks and scripted hooks can remove or replace items.
        InventoryTransaction event{ id, equipping ? Action::Equip : action, request.mSequence,
            actor->mState.mPosition, !transaction.mTaken.empty() };
        if (action == Action::Pickup)
        {
            event.mPosition = target->mState.mPosition;
            event.mPlacement = target->mState.mId;
        }
        else if (action == Action::Drop)
        {
            event.mPlacement = transaction.mWrites.back().first.mId;
            event.mPosition = transaction.mWrites.back().first.mPosition;
        }

        event.mItems = std::move(transaction.mEntries);
        commit(transaction, &event);
        mWorld.reportTransaction(event);
        if (mWorld.mItemTaken)
            for (const auto& taken : transaction.mTaken)
            {
                const auto item = mWorld.find(taken.mId);
                if (item && !taken.mHolder)
                    for (const auto* key : { "OwnerRank", "OwnerGlobal" })
                        if (item->mState.mAttributes.contains(key))
                            mWorld.setAttribute(item, key, std::nullopt, true);
                mWorld.mItemTaken(actor, item, taken.mHolder, taken.mOriginal, taken.mCount);
            }
        if (mWorld.mAfterInventory && !mWorld.mInitializingInventory)
            mWorld.mAfterInventory(actor, event);
        if (action == Action::Use && !equipping)
        {
            if (mWorld.mCombatEnabled)
                mWorld.mConsumables.emplace_back(actor, target->mState.mRecord);
            mWorld.consumed(actor, target->mState.mRecord);
        }
        if (!transaction.mTaken.empty())
        {
            const auto& holder = transaction.mTaken.front().mHolder;
            if (holder && holder->mValid && isA(holder->mState.mKind, "Actor"))
                updateLoad(holder->mState.mId);
        }
        updateLoad(id);
        return true;
    }

    bool InventorySystem::canMerge(const ObjectState& incoming, const ObjectPtr& source, const ObjectState& target,
        const Attributes& data) const
    {
        if (!target.mStack || catalog().mDistinctRecords.contains(incoming.mRecord)
            || incoming.mRecord != target.mRecord || incoming.mKind != target.mKind
            || incoming.mAttributes != target.mAttributes || source->mPrivate != data || target.mRevision == UINT32_MAX
            || incoming.mStack->mCount > INT32_MAX - target.mStack->mCount)
            return false;
        const auto* from = mWorld.mReplication.policy(source->mState);
        const auto* to = mWorld.mReplication.policy(target);
        if ((from || to) && (!from || !to || from->mRequiresRule || *from != *to))
            return false;
        auto stack = *incoming.mStack;
        stack.mCount = target.mStack->mCount;
        return stack == *target.mStack;
    }

    bool InventorySystem::mergeTransfer(Transaction& transaction, const ObjectState& incoming, const ObjectPtr& source)
    {
        // Scripted references must retain their identity for pickup callbacks.
        if (!incoming.mStack->mLegacy.mScript.empty())
            return false;
        const auto merge = [&](ObjectState& target) {
            transaction.mEntries.back().mItem = target.mId;
            target.mStack->mCount += incoming.mStack->mCount;
            if (incoming.mId == source->mState.mId)
                transaction.mRemovals.push_back(incoming.mId);
            if (!transaction.mTaken.empty())
                transaction.mTaken.back().mId = target.mId;
        };
        // Take All can have several matching inputs. Extend a staged write rather than
        // overwriting a previous addition with the original destination count.
        for (auto& [state, data] : transaction.mWrites)
            if (state.mParent == incoming.mParent && canMerge(incoming, source, state, data))
            {
                merge(state);
                return true;
            }
        for (const auto& node : transaction.mMergeTargets)
            if (canMerge(incoming, source, node->mState, node->mPrivate)
                && std::ranges::none_of(transaction.mWrites,
                    [&](const auto& write) { return write.first.mId == node->mState.mId; }))
            {
                auto& [state, data] = transaction.mWrites.emplace_back(node->mState, node->mPrivate);
                ++state.mRevision;
                merge(state);
                return true;
            }
        return false;
    }

    bool InventorySystem::stage(Transaction& transaction, const ObjectPtr& actor, const ObjectPtr& item,
        const ObjectPtr& destination, const InventoryRequest& request, bool taking, ActivationFailure& failure)
    {
        const auto& id = actor->mState.mId;
        const auto bag = "inventory:" + id;
        const auto own = mWorld.find(bag);
        auto action = request.mAction;
        auto state = item->mState;
        const auto count = action == Action::TakeAll && state.mStack ? state.mStack->mCount : request.mCount;
        if (!state.mStack || count > state.mStack->mCount || !canSee(id, state)
            || (state.mAttributes.contains("Disabled") && state.mAttributes.at("Disabled") == Value(true)))
            return false;
        const auto& source = item->mState.mParent;
        const bool local = source == bag;
        if (action == Action::Pickup)
        {
            failure = ActivationFailure::Reach;
            if (!source.starts_with("cell:") || !inReach(actor->mState, state, request.mFocus))
                return false;
            if (!state.mStack->mLegacy.mScript.empty() || state.mAttributes.contains("Scripted"))
            {
                failure = ActivationFailure::Rules;
                if (state.mRevision == UINT32_MAX || !state.mStack->mSlot.empty()
                    || (!taking && (!mWorld.mInterceptPickup || mWorld.mInterceptPickup(actor, item))))
                    return false;
                if (!actor->mValid || !item->mValid || item->mState.mRevision != request.mRevision
                    || !mWorld.mReplication.interacts(actor, item) || !inReach(actor->mState, item->mState, request.mFocus))
                    return false;
            }
        }
        else if (!local && (source.starts_with("cell:") || (action != Action::Transfer && action != Action::TakeAll)))
            return false;
        if (action == Action::Transfer
            && (!destination || destination->mState.mKind != Kind::Inventory || !canSee(id, destination->mState)
                || local == (destination == own)))
            return false;
        auto part = request;
        part.mCount = count;
        failure = ActivationFailure::Rules;
        const auto decision = mWorld.mInventoryRule(actor, part, item, destination);
        if (!decision)
            return false;
        action = decision->mAction;
        if (state.mRevision == UINT32_MAX)
            return false;
        if (!state.mStack->mSlot.empty() && action != Action::Unequip)
        {
            const bool receiving
                = !local && (action == Action::TakeAll || (action == Action::Transfer && destination == own));
            if (!receiving && (action != Action::Drop || request.mSlot != state.mStack->mSlot))
                return false;
            // The inventory rules authorize access. Equipment belongs to the source holder,
            // and a partial move leaves its remaining stack equipped.
            if (count == state.mStack->mCount)
            {
                const auto inventory = mWorld.find(source);
                const auto holder = inventory ? mWorld.find(inventory->mState.mParent) : nullptr;
                if (!holder)
                    return false;
                const auto gear = mWorld.find("equipment:" + holder->mState.mId);
                if (!gear || gear->mState.mRevision == UINT32_MAX)
                    return false;
                // Take All can remove multiple slots. Stage a single revision for the entire loadout.
                auto write = std::ranges::find_if(transaction.mWrites,
                    [&](const auto& entry) { return entry.first.mId == gear->mState.mId; });
                if (write == transaction.mWrites.end())
                {
                    transaction.mWrites.emplace_back(gear->mState, gear->mPrivate);
                    write = std::prev(transaction.mWrites.end());
                    ++write->first.mRevision;
                }
                auto& slots = write->first.mSlots;
                const auto slot = slots.find(state.mStack->mSlot);
                if (slot == slots.end() || slot->second != state.mRecord)
                    return false;
                transaction.mEquipmentChanges.push_back({ holder, item, slot->first, Action::Unequip });
                slots.erase(slot);
            }
        }
        if (action == Action::Read)
        {
            if (!taking)
            {
                transaction.mReading = true;
                return true;
            }
            action = Action::Pickup;
        }
        if (action == Action::Craft)
        {
            transaction.mCrafting = true;
            return local && request.mAction == Action::Use && count == 1;
        }
        auto& entry = transaction.mEntries.emplace_back(
            InventoryEntry{ state.mRecord, count, state.mId, state.mId, source, source });
        if (decision->mUseInPlace)
        {
            transaction.mUseInPlace = true;
            return local && request.mAction == Action::Use && action == Action::Use && count == 1;
        }
        transaction.mTouched.insert(source);
        ++state.mRevision;
        switch (action)
        {
            case Action::Transfer:
            case Action::TakeAll:
            case Action::Pickup:
            case Action::Drop:
            case Action::Split:
            case Action::Destroy:
            case Action::Use:
            {
                if (action == Action::Split && count == state.mStack->mCount)
                    return false;
                if (count < state.mStack->mCount)
                {
                    state.mStack->mCount -= count;
                    transaction.mWrites.emplace_back(state, item->mPrivate);
                    state.mId = allocateId();
                    state.mNetworkId = 0;
                    state.mStack->mCount = count;
                }
                else if (action == Action::Destroy || action == Action::Use)
                    transaction.mRemovals.push_back(state.mId);
                if (action == Action::Destroy || action == Action::Use)
                {
                    entry.mItem.clear();
                    entry.mDestination.clear();
                    return true;
                }
                state.mStack->mSlot.clear();
                if (action == Action::Drop)
                {
                    state.mParent = actor->mState.mParent;
                    state.mPosition = decision->mDropPosition.value_or(actor->mState.mPosition);
                    state.mRotation = { 0, 0, actor->mState.mRotation.mZ };
                    if (mAlignPlacement)
                        mAlignPlacement(state);
                }
                else
                {
                    state.mParent = action == Action::Transfer ? request.mDestination : bag;
                    state.mPosition = {};
                    if (destination && state.mParent != bag && destination->mState.mCapacity >= 0
                        && mWorld.totalWeight(state.mParent) + double(state.mStack->mWeight) * count
                            > destination->mState.mCapacity)
                        return false;
                }
                if (!local && state.mParent == bag)
                {
                    const auto inventory = mWorld.find(source);
                    const auto holder = inventory && inventory->mState.mKind == Kind::Inventory
                        ? mWorld.find(inventory->mState.mParent) : nullptr;
                    transaction.mTaken.push_back({ state.mId, holder, item->mState, count });
                    // Placement ownership does not travel with a carried stack or its later drops.
                    state.mStack->mLegacy.mOwner.clear();
                    state.mStack->mLegacy.mFaction.clear();
                    state.mAttributes.erase("OwnerRank");
                    state.mAttributes.erase("OwnerGlobal");
                }
                if (state.mParent.starts_with("inventory:"))
                    state.mRigidBodies.clear();
                entry.mItem = state.mId;
                entry.mDestination = state.mParent;
                transaction.mTouched.insert(state.mParent);
                if ((action == Action::Transfer || action == Action::TakeAll)
                    && mergeTransfer(transaction, state, item))
                    return true;
                if (state.mId != item->mState.mId && mWorld.mReplication.policy(item->mState))
                    transaction.mSplits.emplace_back(item, state.mId);
                break;
            }
            case Action::Merge:
            {
                if (!destination || destination == item || destination->mState.mParent != bag
                    || count != state.mStack->mCount
                    || !canMerge(state, item, destination->mState, destination->mPrivate))
                    return false;
                entry.mItem = destination->mState.mId;
                auto merged = destination->mState;
                merged.mStack->mCount += count;
                ++merged.mRevision;
                transaction.mWrites.emplace_back(std::move(merged), destination->mPrivate);
                transaction.mRemovals.push_back(state.mId);
                return true;
            }
            case Action::Equip:
            case Action::Unequip:
            {
                const auto gear = mWorld.find("equipment:" + id);
                if (!gear || request.mSlot.empty() || request.mSlot.size() > 64)
                    return false;
                auto slots = gear->mState;
                if (slots.mRevision == UINT32_MAX)
                    return false;
                if (action == Action::Equip)
                {
                    if (decision->mEquipOne && state.mStack->mCount > 1)
                    {
                        entry.mCount = 1;
                        transaction.mSplitForEquip = true;
                        state.mStack->mCount = 1;
                    }
                    else if (count != state.mStack->mCount)
                        return false;
                    // Stage every conflicting primary assignment before requesting any vetoes.
                    const auto coverage = mWorld.equipmentCoverage(item, request.mSlot);
                    if (coverage.empty())
                        return false;
                    for (const auto& [primary, record] : gear->mState.mSlots)
                    {
                        if (!mWorld.mEquipmentCoverage && primary != request.mSlot)
                            continue;
                        const auto previous = mWorld.equipped(id, primary);
                        if (!previous || previous->mState.mRecord != record)
                            return false;
                        const auto occupied = mWorld.equipmentCoverage(previous, primary);
                        if (occupied.empty())
                            return false;
                        if (!std::ranges::any_of(occupied, [&](const auto& slot) { return coverage.contains(slot); }))
                            continue;
                        if (previous == item || previous->mState.mRevision == UINT32_MAX)
                            return false;
                        auto replaced = previous->mState;
                        const InventoryRequest remove{ Action::Unequip, replaced.mId, {}, primary,
                            replaced.mStack->mCount, replaced.mRevision };
                        const auto allowed = mWorld.mInventoryRule(actor, remove, previous, {});
                        if (!allowed || allowed->mAction != Action::Unequip)
                            return false;
                        replaced.mStack->mSlot.clear();
                        ++replaced.mRevision;
                        slots.mSlots.erase(primary);
                        transaction.mWrites.emplace_back(std::move(replaced), previous->mPrivate);
                        transaction.mEquipmentChanges.push_back({ actor, previous, primary, Action::Unequip });
                    }
                    slots.mSlots.insert_or_assign(request.mSlot, state.mRecord);
                    state.mStack->mSlot = request.mSlot;
                }
                else
                {
                    if (state.mStack->mSlot != request.mSlot)
                        return false;
                    slots.mSlots.erase(request.mSlot);
                    state.mStack->mSlot.clear();
                }
                transaction.mEquipmentChanges.push_back({ actor, item, request.mSlot, action });
                ++slots.mRevision;
                transaction.mWrites.emplace_back(std::move(slots), gear->mPrivate);
                break;
            }
            default:
                return false;
        }
        transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
        return true;
    }

    bool InventorySystem::transfer(const ObjectPtr& actor, const std::vector<Transfer>& transfers,
        const ObjectPtr& vendor, int price)
    {
        if (!mWorld.authority() || mWorld.mEvaluating || !actor || !actor->mValid)
            return false;
        const auto bag = "inventory:" + actor->mState.mId;
        const auto gear = mWorld.find("equipment:" + actor->mState.mId);
        std::set<std::string> seen;
        std::optional<ObjectState> equipment;
        Transaction transaction;
        if (vendor && (!vendor->mValid || vendor->mState.mId == bag || transfers.empty()))
            return false;
        for (const auto& [item, recipient, count] : transfers)
        {
            if (!item || !item->mValid || !item->mState.mStack
                || !seen.insert(item->mState.mId).second || count == 0 || count > item->mState.mStack->mCount
                || item->mState.mRevision == UINT32_MAX)
                return false;
            const auto& source = item->mState.mParent;
            if (source != bag)
            {
                // Only the trusted SERVER settlement operation can include external stock.
                if (!vendor || !recipient || recipient->mState.mId != bag || !item->mState.mStack->mSlot.empty())
                    return false;
                if (source.starts_with("inventory:"))
                    transaction.mTouched.insert(source);
                else if (!source.starts_with("cell:"))
                    return false;
            }
            else if (vendor && recipient != vendor)
                return false;
            auto state = item->mState;
            ++state.mRevision;
            const bool partial = count < state.mStack->mCount;
            if (partial)
            {
                if (!vendor && !state.mStack->mSlot.empty())
                    return false;
                state.mStack->mCount -= count;
                transaction.mWrites.emplace_back(state, item->mPrivate);
                state.mStack->mSlot.clear();
                state.mId = allocateId();
                state.mNetworkId = 0;
                state.mStack->mCount = count;
                if (recipient && mWorld.mReplication.policy(item->mState))
                    transaction.mSplits.emplace_back(item, state.mId);
            }
            else if (!state.mStack->mSlot.empty())
            {
                if (!gear || gear->mState.mRevision == UINT32_MAX)
                    return false;
                if (!equipment)
                    equipment = gear->mState;
                transaction.mEquipmentChanges.push_back({ actor, item, state.mStack->mSlot, Action::Unequip });
                equipment->mSlots.erase(state.mStack->mSlot);
                state.mStack->mSlot.clear();
            }
            transaction.mEntries.push_back({ state.mRecord, count, recipient ? state.mId : std::string{},
                item->mState.mId, source, recipient ? recipient->mState.mId : std::string{} });
            if (recipient)
            {
                if (!recipient->mValid || recipient->mState.mKind != Kind::Inventory || recipient->mState.mId == source)
                    return false;
                if (vendor)
                {
                    state.mStack->mLegacy.mOwner.clear();
                    state.mStack->mLegacy.mFaction.clear();
                    state.mAttributes.erase("OwnerGlobal");
                    state.mAttributes.erase("OwnerRank");
                }
                state.mParent = recipient->mState.mId;
                transaction.mTouched.insert(state.mParent);
                transaction.mWrites.emplace_back(std::move(state), item->mPrivate);
            }
            else if (!partial)
                transaction.mRemovals.push_back(state.mId);
        }
        if (equipment)
        {
            ++equipment->mRevision;
            transaction.mWrites.emplace_back(std::move(*equipment), gear->mPrivate);
        }
        transaction.mTouched.insert(bag);
        if (vendor)
        {
            const auto customer = mWorld.find(bag);
            if (!customer || !stagePayment(transaction, customer, vendor, price))
                return false;
            if (mWorld.mEquipmentRequested)
            {
                WorldEvaluation evaluating(mWorld);
                for (const auto& change : transaction.mEquipmentChanges)
                    if (mWorld.mEquipmentRequested(change) != World::EquipmentDecision::Allow)
                        return false;
            }
        }
        for (const auto& id : transaction.mTouched)
        {
            const auto inventory = mWorld.find(id);
            if (!inventory || inventory->mState.mRevision == UINT32_MAX)
                return false;
        }
        for (const auto& id : transaction.mTouched)
        {
            const auto inventory = mWorld.find(id);
            if (!inventory->mState.mResolved)
                resolve(inventory, 1);
        }
        const bool acquired = std::ranges::any_of(transaction.mEntries,
            [&](const auto& entry) { return entry.mDestination == bag; });
        InventoryTransaction event{ actor->mState.mId, Action::Transfer, 0, actor->mState.mPosition, acquired,
            std::move(transaction.mEntries) };
        commit(transaction, &event);
        mWorld.reportTransaction(std::move(event), true);
        for (const auto& id : transaction.mTouched)
        {
            const auto holder = mWorld.find(mWorld.find(id)->mState.mParent);
            if (holder && isA(holder->mState.mKind, "Actor"))
                updateLoad(holder->mState.mId);
        }
        return true;
    }

    void InventorySystem::commit(Transaction& transaction, InventoryTransaction* event)
    {
        if (event && !mWorld.mInitializingInventory)
            for (const auto& change : transaction.mEquipmentChanges)
                event->mAssignments.push_back({ change.mActor->mState.mId, change.mItem->mState.mId,
                    change.mItem->mState.mRecord, change.mAction });
        for (auto& [state, data] : transaction.mWrites)
        {
            if (state.mStack && state.mNetworkId && mWorld.mDisabledChanged)
            {
                const auto old = mWorld.find(state.mId);
                if (old && old->mState.mParent != state.mParent)
                    mWorld.mDisabledChanged(state);
            }
            restore(std::move(state), std::move(data));
        }
        for (const auto& [source, id] : transaction.mSplits)
            mWorld.mReplication.inherit(source, mWorld.find(id));
        for (const auto& key : transaction.mRemovals)
        {
            if (auto item = mWorld.find(key))
                mWorld.mReplication.forget(item);
            mWorld.remove(key);
        }
        for (const auto& key : transaction.mTouched)
        {
            if (const auto node = mWorld.find(key); node && node->mState.mKind == Kind::Inventory)
            {
                auto state = node->mState;
                ++state.mRevision;
                mWorld.put(std::move(state));
            }
        }
        if (mWorld.mEquipmentChanged && !mWorld.mInitializingInventory)
            for (const auto& change : transaction.mEquipmentChanges)
                mWorld.mEquipmentChanged(change);
    }
}
