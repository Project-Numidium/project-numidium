#include "inventoryadapter.hpp"
#include "worldadapter.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/action.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/worldmodel.hpp"

#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadweap.hpp>

#include <algorithm>

namespace LuaV2
{
    namespace
    {
        using MWWorld::ConstPtr;
        using MWWorld::Ptr;
        constexpr std::string_view slots[] = { "Helmet", "Cuirass", "Greaves", "LeftPauldron", "RightPauldron",
            "LeftGauntlet", "RightGauntlet", "Boots", "Shirt", "Pants", "Skirt", "Robe", "LeftRing", "RightRing",
            "Amulet", "Belt", "CarriedRight", "CarriedLeft", "Ammunition" };
        static_assert(std::size(slots) == MWWorld::InventoryStore::Slots);

        Kind itemKind(const ConstPtr& ptr)
        {
            switch (ptr.getType())
            {
                case ESM::REC_APPA:
                    return Kind::Apparatus;
                case ESM::REC_CLOT:
                    return Kind::Clothing;
                case ESM::REC_LIGH:
                    return Kind::Light;
                case ESM::REC_LOCK:
                    return Kind::Lockpick;
                case ESM::REC_MISC:
                    return Kind::Miscellaneous;
                case ESM::REC_ALCH:
                    return Kind::Potion;
                case ESM::REC_PROB:
                    return Kind::Probe;
                case ESM::REC_REPA:
                    return Kind::Repair;
                case ESM::REC_ARMO:
                    return Kind::Armor;
                case ESM::REC_BOOK:
                    return Kind::Book;
                case ESM::REC_INGR:
                    return Kind::Ingredient;
                case ESM::REC_WEAP:
                    return Kind::Weapon;
                default:
                    return Kind::Item;
            }
        }

        int nativeItemType(const ConstPtr& ptr)
        {
            switch (ptr.getType())
            {
                case ESM::REC_ARMO:
                    return ptr.get<ESM::Armor>()->mBase->mData.mType;
                case ESM::REC_CLOT:
                    return ptr.get<ESM::Clothing>()->mBase->mData.mType;
                case ESM::REC_WEAP:
                    return ESM::Weapon::refIdToIndex(ptr.get<ESM::Weapon>()->mBase->mData.mType);
                default:
                    return -1;
            }
        }

        bool accessible(const Ptr& player, const Ptr& target)
        {
            if (target.isEmpty() || !target.isInCell() || target.getCell() != player.getCell()
                || target.getBase()->isDeleted() || !target.getRefData().isEnabled()
                || !target.getClass().getScript(target).empty() || target.getCellRef().isLocked()
                || !target.getCellRef().getTrap().empty())
                return false;
            const auto& env = MWBase::Environment::get();
            const auto offset = target.getRefData().getPosition().asVec3() - player.getRefData().getPosition().asVec3();
            Ptr victim;
            return offset.length() <= env.getWorld()->getMaxActivationDistance()
                && env.getMechanicsManager()->isAllowedToUse(player, target, victim);
        }
    }

    std::string_view equipmentSlotName(int index)
    {
        return index >= 0 && index < MWWorld::InventoryStore::Slots ? slots[index] : std::string_view{};
    }

    void applyAppearance(const Ptr& actor, const ObjectState& gear, bool resident)
    {
        // These copies are local to the network scene. Only the server decides what is equipped.
        auto& store = actor.getClass().getInventoryStore(actor);
        const auto& env = MWBase::Environment::get();
        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            const auto desired = gear.mSlots.find(std::string(slots[slot]));
            // The server may only have selected combat gear. Keep the resident's existing outfit.
            if (resident && desired == gear.mSlots.end() && slots[slot] != "CarriedRight"
                && slots[slot] != "CarriedLeft" && slots[slot] != "Ammunition")
                continue;
            const auto current = store.getSlot(slot);
            if (current != store.end())
            {
                if (desired != gear.mSlots.end()
                    && "record:" + current->getCellRef().getRefId().serializeText() == desired->second)
                    continue;
                const auto ptr = *current;
                store.remove(ptr, 1, false);
            }
            if (desired == gear.mSlots.end() || !desired->second.starts_with("record:"))
                continue;
            const auto id = ESM::RefId::deserializeText(desired->second.substr(7));
            const MWWorld::ManualRef ref(*env.getESMStore(), id);
            const auto& ptr = ref.getPtr();
            const auto allowed = ptr.getClass().getEquipmentSlots(ptr).first;
            if (std::ranges::find(allowed, slot) != allowed.end())
                store.equip(slot, store.add(ptr, 1, false));
        }
    }

    ObjectState readNativeItemRecord(const ConstPtr& ptr, const std::string& id)
    {
        const auto& cls = ptr.getClass();
        ObjectState record{ .mId = id,
            .mKind = Kind::Record,
            .mName = std::string(cls.getName(ptr)),
            .mModel = std::string(cls.getModel(ptr).value()) };
        record.mAttributes["Icon"] = std::string(cls.getInventoryIcon(ptr).value());
        record.mAttributes["Value"] = static_cast<double>(cls.getValue(ptr));
        if (const auto enchantment = cls.getEnchantment(ptr); !enchantment.empty())
            record.mAttributes["EnchantmentId"] = enchantment.serializeText();
        if (const int type = nativeItemType(ptr); type >= 0)
            record.mAttributes["Type"] = static_cast<double>(type);
        return record;
    }

    ItemStack readNativeStack(const ConstPtr& ptr)
    {
        const auto& ref = ptr.getCellRef();
        const auto& cls = ptr.getClass();
        ItemStack item;
        item.mCount = ref.getCount();
        item.mWeight = cls.getWeight(ptr);
        item.mCharge = ref.getEnchantmentCharge();
        if (cls.hasItemHealth(ptr))
            item.mCondition = cls.getItemHealth(ptr);
        if (!ref.getOwner().empty())
            item.mOwner = ref.getOwner().serializeText();
        if (!ref.getFaction().empty())
            item.mFaction = ref.getFaction().serializeText();
        if (!ref.getSoul().empty())
            item.mSoul = ref.getSoul().serializeText();
        if (!cls.getScript(ptr).empty())
            item.mScript = cls.getScript(ptr).serializeText();
        item.mType = nativeItemType(ptr);
        return item;
    }

    bool WorldAdapter::openContainer(World& world, const std::string& id)
    {
        const auto holder = world.find(id);
        const auto& env = MWBase::Environment::get();
        const auto player = env.getWorld()->getPlayerPtr();
        const auto it = mReferences.find(id);
        if (!holder || holder->mState.mKind != Kind::Container || it == mReferences.end())
            return false;
        const auto ptr = env.getWorldModel()->getPtr(it->second);
        if (!accessible(player, ptr) || !ptr.getCellRef().getOwner().empty() || !ptr.getCellRef().getFaction().empty())
            return false;
        // Specialized native models still handle scripted, owned and actor inventories.
        InventoryRequest request{
            .mAction = InventoryAction::Open, .mTarget = id, .mRevision = holder->mState.mRevision
        };
        if (!executeInventory(world, player.getCellRef().getRefNum().toString(), request, false))
            env.getMechanicsManager()->onClose(ptr);
        return true;
    }

    void WorldAdapter::syncInventory(World& world)
    {
        const auto& env = MWBase::Environment::get();
        auto& model = *env.getWorldModel();
        const auto player = env.getWorld()->getPlayerPtr();
        std::set<std::string> active;
        const auto sync = [&](const Ptr& owner) {
            const auto id = owner.getCellRef().getRefNum().toString();
            const auto holder = world.find("inventory:" + id);
            if (!holder)
                return;
            auto inventory = holder->mState;
            auto& store = owner.getClass().getContainerStore(owner);
            inventory.mCapacity = owner.getClass().getCapacity(owner);
            inventory.mResolved = true;
            if (owner == player)
                inventory.mEncumbrance = owner.getClass().getEncumbrance(owner);
            std::map<std::string, std::string> equipped;
            if (owner == player)
            {
                auto& native = owner.getClass().getInventoryStore(owner);
                auto gear = world.find("equipment:" + id)->mState;
                gear.mSlots.clear();
                for (int i = 0; i < MWWorld::InventoryStore::Slots; ++i)
                {
                    const auto it = native.getSlot(i);
                    if (it == native.end())
                        continue;
                    if (!it->getCellRef().getRefNum().isSet())
                        model.registerPtr(*it);
                    const std::string slot(slots[i]);
                    equipped[it->getCellRef().getRefNum().toString()] = slot;
                    gear.mSlots[slot] = "record:" + it->getCellRef().getRefId().serializeText();
                }
                if (gear.mSlots != world.find(gear.mId)->mState.mSlots)
                    ++gear.mRevision;
                world.put(std::move(gear));
            }
            for (const auto& ptr : store)
            {
                if (!ptr.getCellRef().getRefNum().isSet())
                    model.registerPtr(ptr);
                const auto ref = ptr.getCellRef().getRefNum();
                const auto key = ref.toString();
                active.insert(key);
                mReferences[key] = ref;
                const auto record = "record:" + ptr.getCellRef().getRefId().serializeText();
                const std::string name(ptr.getClass().getName(ptr));
                if (!world.find(record))
                    world.put(readNativeItemRecord(ptr, record));
                ObjectState state{ .mId = key,
                    .mKind = itemKind(ptr),
                    .mName = name,
                    .mParent = inventory.mId,
                    .mRecord = record,
                    .mStack = readNativeStack(ptr) };
                if (auto slot = equipped.find(key); slot != equipped.end())
                    state.mStack->mSlot = slot->second;
                const auto current = world.find(key);
                if (current)
                {
                    state.mRevision = current->mState.mRevision;
                    if (current->mState.mParent != inventory.mId && current->mState.mParent.starts_with("inventory:"))
                    {
                        if (const auto previous = world.find(current->mState.mParent))
                        {
                            auto source = previous->mState;
                            ++source.mRevision;
                            world.put(std::move(source));
                        }
                    }
                }
                if (!current || current->mState.mStack != state.mStack || current->mState.mParent != state.mParent)
                {
                    ++state.mRevision;
                    ++inventory.mRevision;
                }
                world.put(std::move(state));
            }
            world.put(std::move(inventory));
        };
        sync(player);
        if (!mOpenContainer.empty())
        {
            auto ref = mReferences.find(mOpenContainer);
            const auto container = ref == mReferences.end() ? Ptr{} : model.getPtr(ref->second);
            if (accessible(player, container))
                sync(container);
            else
            {
                if (!container.isEmpty())
                    env.getMechanicsManager()->onClose(container);
                mOpenContainer.clear();
            }
        }
        // Empty containers also lose access on close, even without a stack removal.
        if (mLastContainer != mOpenContainer)
        {
            if (!mLastContainer.empty())
                if (const auto previous = world.find("inventory:" + mLastContainer))
                {
                    auto state = previous->mState;
                    state.mResolved = false;
                    world.put(std::move(state));
                }
            mLastContainer = mOpenContainer;
        }
        for (const auto& key : mStacks)
        {
            if (active.contains(key))
                continue;
            const auto item = world.find(key);
            if (item && item->mState.mParent.starts_with("inventory:"))
            {
                if (auto bag = world.find(item->mState.mParent))
                {
                    auto state = bag->mState;
                    ++state.mRevision;
                    if (state.mParent != mOpenContainer && state.mParent != player.getCellRef().getRefNum().toString())
                        state.mResolved = false;
                    world.put(std::move(state));
                }
                world.remove(key);
                mReferences.erase(key);
            }
        }
        mStacks = std::move(active);
    }

    bool WorldAdapter::executeInventory(
        World& world, std::string_view actorId, const InventoryRequest& request, bool privileged)
    {
        using Action = InventoryAction;
        const auto& env = MWBase::Environment::get();
        auto& engine = *env.getWorld();
        auto& model = *env.getWorldModel();
        const auto player = engine.getPlayerPtr();
        const auto actor = world.find(actorId);
        if (!actor || actorId != player.getCellRef().getRefNum().toString() || world.mEvaluating || !request.mCount
            || request.mCount > INT32_MAX)
            return false;
        const auto lookup = [&](const std::string& id) {
            auto it = mReferences.find(id);
            return it == mReferences.end() ? Ptr{} : model.getPtr(it->second);
        };
        auto& inventory = player.getClass().getInventoryStore(player);
        const auto count = static_cast<int>(request.mCount);
        const auto action = request.mAction;
        syncInventory(world);
        InventoryTransaction event{ actor->mState.mId, action, request.mSequence, actor->mState.mPosition };
        const auto finish = [&] {
            syncInventory(world);
            world.reportTransaction(std::move(event));
            return true;
        };
        if (action == Action::Close)
        {
            const auto previous = lookup(mOpenContainer);
            if (!previous.isEmpty())
                env.getMechanicsManager()->onClose(previous);
            mOpenContainer.clear();
            return finish();
        }
        if (action == Action::Create)
        {
            if (!privileged || !request.mTarget.starts_with("record:"))
                return false;
            const MWWorld::ManualRef ref(*env.getESMStore(), ESM::RefId::deserializeText(request.mTarget.substr(7)));
            if (!ref.getPtr().getClass().isItem(ref.getPtr()))
                return false;
            inventory.add(ref.getPtr(), count, false);
            event.mAcquired = true;
            event.mItems.push_back({ request.mTarget, request.mCount });
            return finish();
        }
        const auto target = world.find(request.mTarget);
        const auto destination = world.find(request.mDestination);
        if (action >= Action::CheckAccess || !target || target->mState.mRevision != request.mRevision
            || (!request.mDestination.empty()
                && (!destination || destination->mState.mRevision != request.mDestinationRevision)))
            return false;
        const auto ptr = lookup(request.mTarget);
        if (action == Action::Open)
        {
            if (target->mState.mKind != Kind::Container || !accessible(player, ptr)
                || !world.mInventoryRule(actor, request, target, {}))
                return false;
            ptr.getClass().getContainerStore(ptr).resolve();
            mOpenContainer = request.mTarget;
            return finish();
        }

        const auto container = lookup(mOpenContainer);
        const auto bag = "inventory:" + actor->mState.mId;
        const auto other = "inventory:" + mOpenContainer;
        if (action == Action::TakeAll)
        {
            if (container.isEmpty() || request.mTarget != other || !accessible(player, container))
                return false;
            auto& store = container.getClass().getContainerStore(container);
            std::vector<Ptr> items;
            for (const auto& item : store)
            {
                const auto stack = world.find(item.getCellRef().getRefNum().toString());
                auto part = request;
                part.mCount = item.getCellRef().getCount();
                if (!stack || !world.mInventoryRule(actor, part, stack, {}))
                    return false;
                items.push_back(item);
                event.mItems.push_back({ stack->mState.mRecord, part.mCount });
            }
            event.mAcquired = true;
            for (const auto& item : items)
            {
                const auto amount = item.getCellRef().getCount();
                inventory.add(item, amount, false);
                store.remove(item, amount);
            }
            return finish();
        }
        if (ptr.isEmpty() || !target->mState.mStack || count > ptr.getCellRef().getCount()
            || !world.mInventoryRule(actor, request, target, destination))
            return false;
        const auto& item = *target->mState.mStack;
        // Native Use handles its own feedback, including actions that never change the inventory.
        if (action != Action::Use)
            event.mItems.push_back({ target->mState.mRecord, request.mCount });
        if (action == Action::Pickup)
        {
            if (!accessible(player, ptr) || !ptr.getClass().isItem(ptr) || count != ptr.getCellRef().getCount()
                || engine.getFocusObject() != ptr)
                return false;
            event.mAcquired = true;
            event.mPosition = target->mState.mPosition;
            ptr.getClass().activate(ptr, player)->execute(player, true);
            if (!ptr.getBase()->isDeleted())
                return false;
            world.remove(request.mTarget);
            return finish();
        }
        if (!item.mSlot.empty() && action != Action::Unequip)
            return false;
        if (action == Action::Transfer)
        {
            if (container.isEmpty() || !accessible(player, container))
                return false;
            auto& store = container.getClass().getContainerStore(container);
            const bool take = ptr.getContainerStore() == &store;
            event.mAcquired = take;
            if (take ? request.mDestination != bag
                     : (ptr.getContainerStore() != &inventory || request.mDestination != other))
                return false;
            if (!take
                && ((container.get<ESM::Container>()->mBase->mFlags & ESM::Container::Organic)
                    || store.getWeight() + item.mWeight * count > container.getClass().getCapacity(container)))
                return false;
            auto& from = take ? store : inventory;
            auto& to = take ? inventory : store;
            // A split must not register two live stacks with the same RefNum.
            if (count < ptr.getCellRef().getCount())
            {
                const MWWorld::ManualRef copy(*env.getESMStore(), ptr, count);
                to.add(copy.getPtr(), count, false);
            }
            else
                to.add(ptr, count, false);
            from.remove(ptr, count);
            return finish();
        }
        if (ptr.getContainerStore() != &inventory)
            return false;
        switch (action)
        {
            case Action::Destroy:
                if (!privileged)
                    return false;
                inventory.remove(ptr, count);
                break;
            case Action::Drop:
                if (engine.dropObjectOnGround(player, ptr, count).isEmpty())
                    return false;
                inventory.remove(ptr, count);
                break;
            case Action::Split:
                if (inventory.unstack(ptr, count) == inventory.end())
                    return false;
                break;
            case Action::Merge:
            {
                const auto otherItem = lookup(request.mDestination);
                if (otherItem.isEmpty() || otherItem.getContainerStore() != &inventory || request.mCount != item.mCount
                    || !inventory.stacks(otherItem, ptr) || target->mPrivate != destination->mPrivate
                    || target->mState.mAttributes != destination->mState.mAttributes)
                    return false;
                for (const auto& candidate : inventory)
                {
                    if (inventory.stacks(candidate, ptr))
                    {
                        if (candidate != otherItem)
                            return false;
                        break;
                    }
                }
                inventory.restack(ptr);
                break;
            }
            case Action::Equip:
            {
                auto it = std::ranges::find(slots, request.mSlot);
                if (it == std::end(slots) || ptr.getClass().canBeEquipped(ptr, player).first != 1)
                    return false;
                const int slot = static_cast<int>(it - std::begin(slots));
                const auto allowed = ptr.getClass().getEquipmentSlots(ptr).first;
                if (std::ranges::find(allowed, slot) == allowed.end() || inventory.getSlot(slot) != inventory.end())
                    return false;
                for (auto iter = inventory.begin(); iter != inventory.end(); ++iter)
                    if (*iter == ptr)
                    {
                        inventory.equip(slot, iter);
                        return finish();
                    }
                return false;
            }
            case Action::Unequip:
                if (item.mSlot.empty() || request.mSlot != item.mSlot)
                    return false;
                inventory.unequipItem(ptr);
                break;
            case Action::Use:
                env.getWindowManager()->useItem(ptr);
                break;
            default:
                return false;
        }
        return finish();
    }
}
