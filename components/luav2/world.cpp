#include "world.hpp"
#include "recordcatalog.hpp"
#include "morrowindrecords.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace LuaV2
{
    namespace
    {
        struct Class
        {
            std::string_view mName;
            Kind mBase;
        };

        constexpr Class classes[] = { { "Object", Kind::Object }, { "Cell", Kind::Object }, { "Player", Kind::Object },
            { "Character", Kind::Object }, { "WorldObject", Kind::Object }, { "Actor", Kind::WorldObject },
            { "NPC", Kind::Actor }, { "Creature", Kind::Actor }, { "Activator", Kind::WorldObject },
            { "Door", Kind::WorldObject }, { "Container", Kind::WorldObject }, { "Static", Kind::WorldObject },
            { "Item", Kind::WorldObject }, { "Armor", Kind::Item }, { "Book", Kind::Item },
            { "Ingredient", Kind::Item }, { "Weapon", Kind::Item },
            { "Apparatus", Kind::Item },
            { "Clothing", Kind::Item },
            { "Light", Kind::Item },
            { "Lockpick", Kind::Item },
            { "Miscellaneous", Kind::Item },
            { "Potion", Kind::Item },
            { "Probe", Kind::Item },
            { "Repair", Kind::Item },
            { "Inventory", Kind::Object },
            { "Equipment", Kind::Object }, { "Record", Kind::Object } };
        static_assert(std::size(classes) == static_cast<unsigned>(Kind::Record) + 1);
    }

    std::string_view className(Kind kind)
    {
        return classes[static_cast<unsigned>(kind)].mName;
    }

    bool isA(Kind kind, std::string_view name)
    {
        while (className(kind) != name)
        {
            if (kind == Kind::Object)
                return false;
            kind = classes[static_cast<unsigned>(kind)].mBase;
        }
        return true;
    }

    float World::interactionReach(const ObjectState& actor, const ObjectState& target) const
    {
        const float base = target.mStack ? itemReach(mActivationDistance, actor.mBounds.mRadius) : mActivationDistance;
        return base + (mReachBonus ? mReachBonus(find(actor.mId), find(target.mId)) : 0.f);
    }

    ObjectPtr World::find(std::string_view id) const
    {
        const auto it = mObjects.find(id);
        return it == mObjects.end() ? nullptr : it->second;
    }

    ObjectPtr World::resolve(std::string_view id) const
    {
        if (id.starts_with("record:"))
            return record(id);
        if (id.starts_with("definition:") && mRecords)
        {
            id.remove_prefix(11);
            const auto split = id.find(':');
            if (split != id.npos)
                if (const auto* definition = mRecords->find(id.substr(split + 1), id.substr(0, split)))
                    return record(*definition);
            return nullptr;
        }
        return find(id);
    }

    ObjectPtr World::record(const RecordDefinition& definition) const
    {
        auto& node = mRecordHandles[&definition];
        if (!node)
        {
            node = std::make_shared<Node>();
            node->mDefinition = &definition;
            auto& state = node->mState;
            state.mKind = Kind::Record;
            state.mId = "record:" + definition.mId;
            if (mRecords->find(definition.mId) != &definition)
                state.mId = "definition:" + std::string(definition.mType->mCollection) + ":" + definition.mId;
            state.mName = definition.mName;
            state.mModel = definition.mModel;
        }
        return node;
    }

    ObjectPtr World::record(std::string_view key, std::string_view collection) const
    {
        if (!key.starts_with("record:"))
            return nullptr;
        const auto id = key.substr(7);
        if (mRecords)
        {
            if (const auto* definition = mRecords->find(id, collection))
                return record(*definition);
            if (mRecords->contains(id))
                return nullptr;
        }
        auto node = find(key);
        if (!node)
            node = find("record:" + RecordCatalog::key(id));
        if (!node || node->mState.mKind != Kind::Record)
            return nullptr;
        if (!collection.empty() && (!node->mDefinition || node->mDefinition->mType->mCollection != collection))
            return nullptr;
        return node;
    }

    void World::activationResolved(std::string_view target, ActivationDecision decision, ActivationFailure failure)
    {
        for (const auto& observer : mObservers)
            if (auto inbox = observer.lock(); inbox && inbox->mActivationResolved)
                inbox->mActivationResolved(target, decision, failure);
    }

    void World::travelStarting(const ObjectPtr& target)
    {
        // Run while the source cell is still available, before the next frame's event dispatch.
        for (const auto& observer : mObservers)
            if (auto inbox = observer.lock(); inbox && inbox->mTravelStarting)
                inbox->mTravelStarting(target);
    }

    void World::activated(const ObjectState& target, std::string actor, std::string action, Point position)
    {
        ActivationEvent event{ target.mId, std::move(actor), std::move(action), position, target.mKind, target.mRecord };
        for (const auto& observer : mObservers)
            if (auto inbox = observer.lock(); inbox && inbox->mActivations.size() < 256)
                inbox->mActivations.push_back(event);
        if (mAuthority && mOutgoingActivations.size() < 256)
            mOutgoingActivations.push_back(std::move(event));
    }

    bool World::allowsActivation(const ObjectPtr& player, const ObjectPtr& target, std::string_view action) const
    {
        if (!player->mState.mInteraction && !player->mState.mSpeech)
            return true;
        return mInteractionRule && mInteractionRule(player, target, action);
    }

    void World::deliver(const RemoteMessage& message)
    {
        for (const auto& observer : mObservers)
            if (auto inbox = observer.lock(); inbox && inbox->mRemoteEvents.size() < 256)
                inbox->mRemoteEvents.push_back(message);
    }

    void World::notify(Event::Type type, const ObjectPtr& object, std::string_view key)
    {
        for (auto& observer : mObservers)
            if (auto inbox = observer.lock())
                inbox->mEvents.push_back({ type, object, std::string(key) });
    }

    std::shared_ptr<World::Inbox> World::observe()
    {
        std::erase_if(mObservers, [](const auto& weak) { return weak.expired(); });
        auto inbox = std::make_shared<Inbox>();
        mObservers.push_back(inbox);
        return inbox;
    }

    std::set<std::string> World::equipmentCoverage(const ObjectPtr& item, const std::string& slot) const
    {
        if (mEquipmentCoverage)
            return mEquipmentCoverage(item, slot);
        return { slot };
    }

    void World::reportTransaction(InventoryTransaction event, bool serverOnly)
    {
        if (event.mItems.empty() || mInitializingInventory)
            return;
        if (mAuthority)
        {
            for (const auto& observer : mObservers)
                if (auto inbox = observer.lock())
                    inbox->mTransactions.push_back(event);
            if (serverOnly)
                return;
            event.mAssignments.clear();
            for (auto& entry : event.mItems)
            {
                if (entry.mDestination != "inventory:" + event.mActor || !event.mAcquired)
                    entry.mItem.clear();
                entry.mSourceItem.clear();
                entry.mSource.clear();
                entry.mDestination.clear();
            }
            if (mOutgoingTransactions.size() < 256)
                mOutgoingTransactions.push_back(std::move(event));
            return;
        }
        for (const auto& observer : mObservers)
            if (auto inbox = observer.lock(); inbox && inbox->mTransactions.size() < 256)
                inbox->mTransactions.push_back(event);
    }

    void World::reportResult(InventoryResult result)
    {
        const auto enqueue = [&](auto& queue) {
            if (queue.size() >= 256)
                queue.pop_front();
            queue.push_back(result);
        };
        bool delivered = false;
        for (auto& observer : mObservers)
            if (auto inbox = observer.lock())
            {
                enqueue(inbox->mResults);
                delivered = true;
            }
        if (!delivered)
            enqueue(mInventoryResults);
    }

    void World::changed(const ObjectPtr& object)
    {
        const auto& state = object->mState;
        if (state.mStack || state.mKind == Kind::Inventory || state.mKind == Kind::Equipment)
            mInventoryDirty = true;
        if (mAuthority && !object->mDirty)
        {
            object->mDirty = true;
            mChanges.push_back(object);
        }
    }

    double World::totalWeight(std::string_view inventory) const
    {
        double weight = 0;
        for (const auto& [id, node] : mObjects)
        {
            const auto& state = node->mState;
            if (state.mParent == inventory && state.mStack)
                weight += static_cast<double>(state.mStack->mWeight) * state.mStack->mCount;
        }
        return weight;
    }

    ObjectPtr World::equipped(std::string_view actor, std::string_view slot) const
    {
        const auto gear = find("equipment:" + std::string(actor));
        if (!gear || !gear->mState.mSlots.contains(std::string(slot)))
            return {};
        const auto inventory = "inventory:" + std::string(actor);
        for (const auto& [id, node] : mObjects)
        {
            const auto& state = node->mState;
            if (state.mParent == inventory && state.mStack && !slot.empty() && state.mStack->mSlot == slot)
                return node;
        }
        return {};
    }

    Physics::BodyFilter World::collisionFilter(const ObjectPtr& actor) const
    {
        if (!mAuthority || !actor || mReplication.mPolicies.empty())
            return {};
        return [this, actor](std::uint32_t body) {
            const auto id = std::to_string(body);
            if (!mReplication.mPolicies.contains(id))
                return true;
            const auto node = find(id);
            return !node || mReplication.interacts(actor, node);
        };
    }

    Physics::Cast World::actorCast(const ObjectPtr& actor, std::string_view cell) const
    {
        const auto& cast = castFor(cell);
        auto filter = collisionFilter(actor);
        const bool push = mDynamics && mDynamics->mActorRadiusScale > 0 && mDynamics->mMaxPushSpeed > 0;
        if (!cast || (!filter && !push))
            return cast;
        return [cast, push, filter = std::move(filter)](Physics::Query query) {
            if (filter)
                query.mFilter = &filter;
            if (push && query.mCylinder)
                query.mIgnoreDynamic = true;
            return cast(query);
        };
    }

    void World::refresh(std::string_view id)
    {
        // A viewer changed. Republish without dirtying the persistence snapshot.
        if (auto node = find(id); node && mAuthority && !node->mDirty)
        {
            node->mDirty = true;
            mChanges.push_back(node);
        }
    }

    void World::itemEvent(const ObjectPtr& item, std::string_view parent, bool added)
    {
        if (mObservers.empty() || !item->mState.mStack)
            return;
        if (const auto inventory = find(parent); inventory && inventory->mState.mKind == Kind::Inventory)
        {
            for (auto& observer : mObservers)
                if (auto inbox = observer.lock())
                    inbox->mEvents.push_back({ Event::Type::Property, inventory, added ? "ItemAdded" : "ItemRemoved", item });
            notify(Event::Type::Property, inventory, "TotalWeight");
        }
    }

    bool isSolidActor(const ObjectState& state)
    {
        if (!isA(state.mKind, "Actor"))
            return false;
        const auto enabled = [&](std::string_view key) {
            const auto it = state.mAttributes.find(key);
            return it != state.mAttributes.end() && it->second == Value(true);
        };
        return !enabled("Disabled") && !enabled("Dead");
    }

    bool sharesSpace(std::string_view cell, std::string_view other)
    {
        // Exterior positions share world coordinates across grid boundaries.
        constexpr std::string_view exterior = "cell:Esm3ExteriorCell:";
        return cell == other || (cell.starts_with(exterior) && other.starts_with(exterior));
    }

    std::optional<ReferenceSnapshot> World::lookupReference(std::string_view id, const ObjectPtr& viewer) const
    {
        if (!mAuthority || id.empty())
            return {};
        auto node = find(id);
        const bool live = node != nullptr;
        if (!node)
            if (const auto it = mDormantReferences.find(id); it != mDormantReferences.end())
                node = it->second.lock();
        const auto player = viewer ? mReplication.player(viewer->mState) : nullptr;
        if (node)
        {
            const auto& state = node->mState;
            if (!state.mParent.starts_with("cell:") || (viewer && live && !mReplication.interacts(viewer, node))
                || (!live && player && !mReplication.permitted(state, player)))
                return {};
            const auto disabled = state.mAttributes.find("Disabled");
            const auto& cell = state.mParent;
            const auto record = state.mRecord.starts_with("record:") ? state.mRecord.substr(7) : state.mRecord;
            ReferenceSnapshot result{ state.mId, record,
                cell, cell.starts_with("cell:Esm3ExteriorCell:") ? "exterior" : cell, state.mPosition, state.mRotation,
                disabled != state.mAttributes.end() && disabled->second == Value(true), live && mActiveCells.contains(cell) };
            if (isA(state.mKind, "Actor"))
            {
                auto& life = result.mActorLife.emplace();
                const auto dead = state.mAttributes.find("Dead");
                life.mDead = dead != state.mAttributes.end() && dead->second == Value(true);
                if (const auto it = state.mAttributes.find("Health"); it != state.mAttributes.end())
                    if (const auto* value = std::get_if<double>(&it->second))
                        life.mHealth = *value;
            }
            return result;
        }
        std::uint32_t number;
        const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), number);
        if (!mReadPlacement || error != std::errc{} || end != id.data() + id.size() || !number
            || id != std::to_string(number))
            return {};
        auto placement = mReadPlacement(number);
        if (placement)
        {
            if (const auto it = mPendingActorLife.find(number); it != mPendingActorLife.end() && placement->mActorLife)
                placement->mActorLife = it->second;
            placement->mActive = mActiveCells.contains(placement->mCell);
            if (player && !mReplication.mPolicies.empty()
                && !mReplication.permitted(ObjectState{ .mId = placement->mId, .mParent = placement->mCell }, player))
                return {};
        }
        return placement;
    }

    namespace
    {
        template <class Set>
        void applyLife(const ActorLife& life, Set set)
        {
            set("Health", *life.mHealth);
            set("KnockedDown", life.mRecoverAt ? std::optional<Value>(true) : std::nullopt);
            set("RecoverAt", life.mRecoverAt ? std::optional<Value>(*life.mRecoverAt) : std::nullopt);
            set("InCombat", std::nullopt);
            set("CombatTarget", std::nullopt);
            set("Dead", life.mDead ? std::optional<Value>(true) : std::nullopt);
        }

        void applyLifeAttributes(const ActorLife& life, Attributes& attributes)
        {
            applyLife(life, [&](const char* name, std::optional<Value> value) {
                if (value)
                    attributes[name] = *value;
                else
                    attributes.erase(name);
            });
        }
    }

    bool World::setActorLife(std::uint32_t id, const ActorLife& life, const ObjectPtr& viewer)
    {
        if (!mAuthority || mEvaluating || !id || !life.mHealth || !std::isfinite(*life.mHealth)
            || (life.mDead ? *life.mHealth != 0 : *life.mHealth <= 0)
            || (life.mRecoverAt && (life.mDead || !std::isfinite(*life.mRecoverAt))))
            return false;
        const auto key = std::to_string(id);
        const auto snapshot = lookupReference(key, viewer);
        if (!snapshot || !snapshot->mActorLife)
            return false;
        if (const auto node = find(key))
            applyLife(life, [&](const char* name, std::optional<Value> value) {
                setAttribute(node, name, std::move(value), true);
            });
        else if (const auto it = mDormantReferences.find(key); it != mDormantReferences.end() && !it->second.expired())
            applyLifeAttributes(life, it->second.lock()->mState.mAttributes);
        else
            mPendingActorLife[id] = life;
        mSimulationDirty = true;
        return true;
    }

    Physics::CharacterSettings World::characterSettings(const ObjectState& actor) const
    {
        auto settings = mCharacterSettings;
        settings.mRadius = actor.mBounds.mRadius;
        settings.mHeight = actor.mBounds.mHeight;
        return settings;
    }

    void World::updateActorMotion(const ObjectPtr& actor, Point position, float yaw, Point inertia,
        const Physics::RecoveryState& recovery, bool grounded)
    {
        // Physics changes only motion. Preserve put's event order and replication
        // without copying and diffing inventory, stats and attributes on every step.
        auto& state = actor->mState;
        const bool moved = state.mPosition != position;
        const bool turned = state.mRotation.mZ != yaw;
        if (!moved && !turned && state.mInertia == inertia && state.mRecovery == recovery
            && state.mGrounded == grounded)
            return;
        if (moved)
            notify(Event::Type::Property, actor, "Position");
        if (turned)
            notify(Event::Type::Property, actor, "Rotation");
        if (moved || turned)
            notify(Event::Type::Property, actor, "Transform");
        if (state.mGrounded != grounded)
            notify(Event::Type::Property, actor, "IsGrounded");
        state.mPosition = position;
        state.mRotation.mZ = yaw;
        state.mInertia = inertia;
        state.mRecovery = recovery;
        state.mGrounded = grounded;
        changed(actor);
    }

    ObjectPtr World::put(ObjectState state, bool updateItemProperties)
    {
        if (state.mId.empty())
            throw std::invalid_argument("Missing world object ID");
        auto& object = mObjects[state.mId];
        if (!object)
        {
            if (mAuthority && !mPendingActorLife.empty() && isA(state.mKind, "Actor")
                && state.mId == std::to_string(state.mNetworkId))
                if (auto pending = mPendingActorLife.extract(state.mNetworkId))
                    applyLifeAttributes(pending.mapped(), state.mAttributes);
            if (mActorBounds && isA(state.mKind, "Actor"))
                state.mBounds = mActorBounds(state, mRecords.get());
            object = std::make_shared<Node>();
            object->mState = std::move(state);
            if (isA(object->mState.mKind, "Actor"))
                mActors.emplace(object->mState.mId, object);
            notify(Event::Type::Added, object);
            itemEvent(object, object->mState.mParent, true);
        }
        else
        {
            auto& old = object->mState;
            if (old.mKind != state.mKind)
                throw std::runtime_error("World object changed class");
            if (mAuthority && state.mKind != Kind::Record)
            {
                if (updateItemProperties && state.mStack)
                {
                    // Keep unrelated attributes authoritative while committing all property edits as one revision.
                    std::erase_if(state.mAttributes, [](const auto& pair) { return !pair.first.starts_with("ItemProperty:"); });
                    for (const auto& [name, value] : old.mAttributes)
                        if (!name.starts_with("ItemProperty:"))
                            state.mAttributes.emplace(name, value);
                }
                else
                    state.mAttributes = old.mAttributes;
            }
            if (old == state)
                return object;

            const auto property = [&](std::string_view key, bool different) {
                if (different)
                    notify(Event::Type::Property, object, key);
            };
            property("ViewerData", old.mViewerData != state.mViewerData);
            property("Revision", old.mRevision != state.mRevision);
            property("Capacity", old.mCapacity != state.mCapacity);
            if (state.mKind == Kind::Inventory && old.mEncumbrance != state.mEncumbrance)
                if (auto owner = find(state.mParent))
                    notify(Event::Type::Property, owner, "Encumbrance");
            property("IsResolved", old.mResolved != state.mResolved);
            property("Slots", old.mSlots != state.mSlots);
            if (old.mMorrowind && state.mMorrowind)
                property("Morrowind.Stats", old.mMorrowind->mStats != state.mMorrowind->mStats);
            if (old.mStack && state.mStack)
            {
                property("Owner", old.mStack->mLegacy.mOwner != state.mStack->mLegacy.mOwner);
                property("Faction", old.mStack->mLegacy.mFaction != state.mStack->mLegacy.mFaction);
                property("Count", old.mStack->mCount != state.mStack->mCount);
                property("EquippedSlot", old.mStack->mSlot != state.mStack->mSlot);
                property("Condition", old.mStack->mLegacy.mCondition != state.mStack->mLegacy.mCondition);
                property("Charge", old.mStack->mLegacy.mCharge != state.mStack->mLegacy.mCharge);
                if (old.mParent != state.mParent)
                {
                    itemEvent(object, old.mParent, false);
                    itemEvent(object, state.mParent, true);
                }
                else if (old.mStack->mCount != state.mStack->mCount || old.mStack->mWeight != state.mStack->mWeight)
                {
                    if (auto inventory = find(state.mParent); inventory && inventory->mState.mKind == Kind::Inventory)
                        notify(Event::Type::Property, inventory, "TotalWeight");
                }
            }
            if (state.mKind == Kind::Record)
            {
                property("Model", old.mModel != state.mModel);
                for (const auto& [key, value] : state.mAttributes)
                    if (key != "Name" && key != "Model")
                        property(key, !old.mAttributes.contains(key) || old.mAttributes.at(key) != value);
            }
            property("Name", old.mName != state.mName);
            property("Parent", old.mParent != state.mParent);
            if (mAuthority && old.mParent != state.mParent && isA(state.mKind, "Actor"))
                mReplication.refresh(object);
            property("Record", old.mRecord != state.mRecord);
            property("Position", old.mPosition != state.mPosition);
            property("Rotation", old.mRotation != state.mRotation);
            property("Transform", old.mPosition != state.mPosition || old.mRotation != state.mRotation);
            property("IsGrounded", old.mGrounded != state.mGrounded);
            property("CollisionHalfDepth", old.mBounds.mHalfDepth != state.mBounds.mHalfDepth);
            property("CollisionHeight", old.mBounds.mHeight != state.mBounds.mHeight);
            property("CollisionRadius", old.mBounds.mRadius != state.mBounds.mRadius);
            property("IsOpen", old.mOpen != state.mOpen);
            property("Actor", old.mActor != state.mActor);
            property("Speech", old.mSpeech != state.mSpeech);
            // Revisions replace pages within the same interaction. Keep the old ID even if
            // the anchor has already been removed by the time scripts receive the event.
            if (mAuthority && old.mInteraction
                && (!state.mInteraction || old.mInteraction->mTarget != state.mInteraction->mTarget))
                notify(Event::Type::InteractionEnded, object, old.mInteraction->mTarget);
            property("Interaction", old.mInteraction != state.mInteraction);
            property("Character", old.mCharacter != state.mCharacter);
            for (const auto& [key, value] : state.mAttributes)
                if (!old.mAttributes.contains(key) || old.mAttributes.at(key) != value)
                    notify(Event::Type::Attribute, object, key);
            for (const auto& [key, value] : old.mAttributes)
                if (!state.mAttributes.contains(key))
                    notify(Event::Type::Attribute, object, key);
            old = std::move(state);
        }
        if (const auto& data = object->mState.mRecordData; data && object->mState.mKind == Kind::Record)
        {
            const auto& snapshot = object->mState;
            const auto& type = MorrowindRecords::collectionType(data->mCollection);
            auto definition = std::make_shared<RecordDefinition>();
            if (mRecords && snapshot.mRecord.starts_with("record:"))
            {
                const auto* base = mRecords->find(std::string_view(snapshot.mRecord).substr(7), data->mCollection);
                if (!base)
                    throw std::invalid_argument("Unknown runtime record source");
                *definition = *base;
            }
            definition->mType = &type;
            definition->mId = snapshot.mId.substr(7);
            definition->mName = snapshot.mName;
            definition->mModel = snapshot.mModel;
            for (const auto& [name, value] : snapshot.mAttributes)
                definition->mFields[name] = value;
            if (data->mCollection == "Potions")
            {
                definition->mFields["AutoCalculate"] = false;
                definition->mFields.try_emplace("ScriptId", std::string{});
            }
            if (!data->mEffects.empty())
                definition->mRows["Effects"] = data->mEffects;
            object->mRuntimeDefinition = std::move(definition);
            object->mDefinition = object->mRuntimeDefinition.get();
            mDynamicRecords[object->mState.mId] = object;
            mInventoryDirty = true;
        }
        changed(object);
        return object;
    }

    void World::remove(std::string_view id)
    {
        const auto it = mObjects.find(id);
        if (it == mObjects.end())
            return;
        const auto object = it->second;
        if (mAuthority && object->mState.mInteraction)
            notify(Event::Type::InteractionEnded, object, object->mState.mInteraction->mTarget);
        mActors.erase(object->mState.mId);
        mObjects.erase(it);
        if (object->mState.mKind == Kind::Record)
            mDynamicRecords.erase(object->mState.mId);
        itemEvent(object, object->mState.mParent, false);
        object->mValid = false;
        changed(object);
        notify(Event::Type::Removed, object);
    }

    void World::invalidateStats(const ObjectPtr& actor)
    {
        actor->mStatCache.reset();
        refresh(actor->mState.mId);
        notify(Event::Type::Property, actor, "Morrowind.Stats");
    }

    void World::setAttribute(const ObjectPtr& object, std::string name, std::optional<Value> value, bool replicate)
    {
        if (!mAuthority || mEvaluating || !object->mValid || object->mState.mKind == Kind::Record)
            throw std::runtime_error("Only SERVER may change a live object's attributes");
        auto& shared = object->mState.mAttributes;
        auto& local = object->mPrivate;
        if (name.empty() || name.size() > 64)
            throw std::invalid_argument("Expected an attribute name of 1 to 64 bytes");
        auto& destination = replicate ? shared : local;
        if (value && destination.contains(name) && destination.at(name) == *value)
            return;
        if (!local.contains(name) && !shared.contains(name))
        {
            if (!value)
                return;
            if (local.size() + shared.size() >= 96)
                throw std::runtime_error("Attribute limit reached");
        }
        const bool wasShared = shared.erase(name) != 0;
        local.erase(name);
        if (value)
            destination.emplace(name, std::move(*value));
        // Fractional Hour is derived from Elapsed. All three advance continuously
        // and are persisted together by the periodic simulation checkpoint.
        if ((object->mState.mId == "simulation" && name != "Seconds" && name != "Elapsed" && name != "Hour")
            || name == "Locked" || name == "LockLevel" || name == "Dead" || name == "Disabled" || name == "Package" || name == "Marker")
            mSimulationDirty = true;
        if (object->mState.mStack)
        {
            ++object->mState.mRevision;
            changed(object);
        }
        if (name == "Fatigue" && object->mState.mMorrowind)
            refresh(object->mState.mId);
        if (wasShared || (replicate && value))
            changed(object);
        mReplication.attributeChanged(object);
        notify(Event::Type::Attribute, object, name);
        if (name == "Disabled" && mDisabledChanged)
            mDisabledChanged(object->mState);
        if (mActorAttributeChanged && isA(object->mState.mKind, "Actor"))
            mActorAttributeChanged(object->mState.mId, name);
    }

    void World::setOpen(const ObjectPtr& object, bool open)
    {
        if (!mAuthority || mEvaluating || !object->mValid || !mDoorWriter
            || (object->mState.mKind != Kind::Door && object->mState.mKind != Kind::Activator))
            throw std::runtime_error("Door cannot be changed here");
        if (open != object->mState.mOpen)
            mDoorWriter(object->mState, open);
    }

    void World::sendChanges(const Send& send)
    {
        for (const auto& object : std::exchange(mChanges, {}))
        {
            object->mDirty = false;
            send(object->mState, !object->mValid);
        }
    }

    void World::apply(const ObjectState& state, bool removed)
    {
        if (removed)
            remove(state.mId);
        else
        {
            if (!mAuthority && mDisabledChanged && isA(state.mKind, "WorldObject") && !state.mStack)
            {
                const auto disabled = [](const ObjectState& object) {
                    const auto it = object.mAttributes.find("Disabled");
                    return it != object.mAttributes.end() && it->second == Value(true);
                };
                const auto previous = find(state.mId);
                if (disabled(state) != (previous && disabled(previous->mState)))
                    mDisabledChanged(state);
            }
            put(state);
        }
    }

    void World::addPlayer(std::string player, std::string character, std::string actor, std::string name)
    {
        put({ .mId = character, .mKind = Kind::Character, .mName = name, .mParent = player });
        mReplication.join(put({ .mId = player, .mKind = Kind::Player, .mName = name, .mCharacter = character, .mActor = actor }));
    }

    void World::removePlayer(std::string_view player)
    {
        if (const auto node = find(player))
        {
            mRequestedConversations.erase(node->mState.mActor);
            if (mAuthority && node->mState.mInteraction)
            {
                if (const auto target = find(node->mState.mInteraction->mTarget))
                {
                    const auto& attributes = target->mState.mAttributes;
                    if (attributes.contains("ConversationTarget")
                        && attributes.at("ConversationTarget") == Value(node->mState.mActor))
                        setAttribute(target, "ConversationTarget", std::nullopt, true);
                }
            }
            mReplication.leave(node);
            remove(node->mState.mActor);
            remove(node->mState.mCharacter);
            remove(player);
        }
    }

    ObjectPtr World::playerFor(std::string_view character) const
    {
        const auto node = find(character);
        if (!node || node->mState.mKind != Kind::Character)
            return {};
        const auto player = find(node->mState.mParent);
        if (!player || player->mState.mKind != Kind::Player || player->mState.mCharacter != character)
            return {};
        return player;
    }
}
