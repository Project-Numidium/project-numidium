#include "../nativefunction.hpp"
#include "types.hpp"

#include <array>

#include <components/detournavigator/agentbounds.hpp>
#include <components/lua/luastate.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/settings/values.hpp>

#include "apps/openmw/mwbase/environment.hpp"
#include "apps/openmw/mwbase/mechanicsmanager.hpp"
#include "apps/openmw/mwbase/windowmanager.hpp"
#include "apps/openmw/mwbase/world.hpp"
#include "apps/openmw/mwmechanics/actorutil.hpp"
#include "apps/openmw/mwmechanics/creaturestats.hpp"
#include "apps/openmw/mwmechanics/drawstate.hpp"
#include "apps/openmw/mwworld/class.hpp"
#include "apps/openmw/mwworld/inventorystore.hpp"
#include "apps/openmw/mwworld/worldmodel.hpp"

#include "../localscripts.hpp"
#include "../luamanagerimp.hpp"
#include "../magicbindings.hpp"
#include "../stats.hpp"

namespace MWLua
{
    using EquipmentItem = std::variant<std::string, ObjectId>;
    using Equipment = std::map<int, EquipmentItem>;
    static constexpr int sAnySlot = -1;

    static std::pair<MWWorld::ContainerStoreIterator, bool> findInInventory(
        MWWorld::ContainerStore& store, const EquipmentItem& item, int slot, bool isInventoryStore)
    {
        auto oldIt = slot != sAnySlot && isInventoryStore ? static_cast<MWWorld::InventoryStore&>(store).getSlot(slot)
                                                          : store.end();
        MWWorld::Ptr itemPtr;

        if (std::holds_alternative<ObjectId>(item))
        {
            itemPtr = MWBase::Environment::get().getWorldModel()->getPtr(std::get<ObjectId>(item));
            if (oldIt != store.end() && *oldIt == itemPtr)
                return { oldIt, true }; // already equipped
            if (itemPtr.isEmpty() || itemPtr.getCellRef().getCount() == 0 || itemPtr.getContainerStore() != &store)
            {
                Log(Debug::Warning) << "Object" << std::get<ObjectId>(item).toString() << " is not in inventory";
                return { store.end(), false };
            }
        }
        else
        {
            const auto& stringId = std::get<std::string>(item);
            ESM::RefId recordId = ESM::RefId::deserializeText(stringId);
            if (oldIt != store.end() && oldIt->getCellRef().getRefId() == recordId)
                return { oldIt, true }; // already equipped
            itemPtr = store.search(recordId);
            if (itemPtr.isEmpty() || itemPtr.getCellRef().getCount() == 0)
            {
                Log(Debug::Warning) << "There is no object with recordId='" << stringId << "' in inventory";
                return { store.end(), false };
            }
        }

        // TODO: Refactor InventoryStore to accept Ptr and get rid of this linear search.
        MWWorld::ContainerStoreIterator it = std::find(store.begin(), store.end(), itemPtr);
        if (it == store.end()) // should never happen
            throw std::logic_error("Item not found in container");

        return { it, false };
    }

    static void setEquipment(const MWWorld::Ptr& actor, const Equipment& equipment)
    {
        bool isPlayer = actor == MWBase::Environment::get().getWorld()->getPlayerPtr();
        MWWorld::InventoryStore& store = actor.getClass().getInventoryStore(actor);
        std::array<bool, MWWorld::InventoryStore::Slots> usedSlots;
        std::fill(usedSlots.begin(), usedSlots.end(), false);

        auto tryEquipToSlot = [&store, &usedSlots, isPlayer](int slot, const EquipmentItem& item) -> bool {
            auto [it, alreadyEquipped] = findInInventory(store, item, slot, true);
            if (alreadyEquipped)
                return true;
            if (it == store.end())
                return false;
            MWWorld::Ptr itemPtr = *it;

            auto [allowedSlots, _] = itemPtr.getClass().getEquipmentSlots(itemPtr);
            bool requestedSlotIsAllowed
                = std::find(allowedSlots.begin(), allowedSlots.end(), slot) != allowedSlots.end();
            if (!requestedSlotIsAllowed)
            {
                auto firstAllowed
                    = std::find_if(allowedSlots.begin(), allowedSlots.end(), [&](int s) { return !usedSlots[s]; });
                if (firstAllowed == allowedSlots.end())
                {
                    Log(Debug::Warning) << "No suitable slot for " << itemPtr.toString();
                    return false;
                }
                slot = *firstAllowed;
            }

            bool skipEquip = false;

            if (isPlayer)
            {
                const ESM::RefId& script = itemPtr.getClass().getScript(itemPtr);
                if (!script.empty())
                {
                    MWScript::Locals& locals = itemPtr.getRefData().getLocals();
                    locals.setVarByInt(script, "onpcequip", 1);
                    skipEquip = locals.getIntVar(script, "pcskipequip") == 1;
                }
            }

            if (!skipEquip)
                store.equip(slot, it);

            return requestedSlotIsAllowed; // return true if equipped to requested slot and false if slot was changed
        };

        for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
        {
            auto oldIt = store.getSlot(slot);
            auto newIt = equipment.find(slot);
            if (newIt == equipment.end())
            {
                if (oldIt != store.end())
                    store.unequipSlot(slot);
                continue;
            }
            if (tryEquipToSlot(slot, newIt->second))
                usedSlots[slot] = true;
        }
        for (const auto& [slot, item] : equipment)
            if (slot >= MWWorld::InventoryStore::Slots)
                tryEquipToSlot(sAnySlot, item);
    }

    static void setSelectedEnchantedItem(const MWWorld::Ptr& actor, const EquipmentItem& item)
    {
        MWWorld::ContainerStore& contStore = actor.getClass().getContainerStore(actor);
        // We're not passing in a specific slot, so ignore the already equipped return value
        auto [it, _] = findInInventory(contStore, item, sAnySlot, actor.getClass().hasInventoryStore(actor));
        if (it == contStore.end())
            return;
        if (!actor.getClass().hasInventoryStore(actor))
        {
            contStore.setSelectedEnchantItem(it);
            return;
        }

        MWWorld::InventoryStore& store = actor.getClass().getInventoryStore(actor);
        MWWorld::Ptr itemPtr = *it;

        // Equip the item if applicable
        auto slots = itemPtr.getClass().getEquipmentSlots(itemPtr);
        if (!slots.first.empty())
        {
            bool alreadyEquipped = false;
            for (auto slot : slots.first)
            {
                if (store.getSlot(slot) == it)
                    alreadyEquipped = true;
            }

            if (!alreadyEquipped)
            {
                MWBase::Environment::get().getWindowManager()->useItem(itemPtr);
                // make sure that item was successfully equipped
                if (!store.isEquipped(itemPtr))
                    return;
            }
        }
        store.setSelectedEnchantItem(it);
        // to reset WindowManager::mSelectedSpell immediately
        MWBase::Environment::get().getWindowManager()->setSelectedEnchantItem(*it);
    }

    void addActorBindings(lua_State* lua, const Context& context)
    {
        using namespace LuaUtil::Binding;
        Native::constants(lua, "STANCE",
            {
                { "Nothing", static_cast<int>(MWMechanics::DrawState::Nothing) },
                { "Weapon", static_cast<int>(MWMechanics::DrawState::Weapon) },
                { "Spell", static_cast<int>(MWMechanics::DrawState::Spell) },
            });
        Native::constants(lua, "EQUIPMENT_SLOT",
            { { "Helmet", static_cast<int>(MWWorld::InventoryStore::Slot_Helmet) },
                { "Cuirass", static_cast<int>(MWWorld::InventoryStore::Slot_Cuirass) },
                { "Greaves", static_cast<int>(MWWorld::InventoryStore::Slot_Greaves) },
                { "LeftPauldron", static_cast<int>(MWWorld::InventoryStore::Slot_LeftPauldron) },
                { "RightPauldron", static_cast<int>(MWWorld::InventoryStore::Slot_RightPauldron) },
                { "LeftGauntlet", static_cast<int>(MWWorld::InventoryStore::Slot_LeftGauntlet) },
                { "RightGauntlet", static_cast<int>(MWWorld::InventoryStore::Slot_RightGauntlet) },
                { "Boots", static_cast<int>(MWWorld::InventoryStore::Slot_Boots) },
                { "Shirt", static_cast<int>(MWWorld::InventoryStore::Slot_Shirt) },
                { "Pants", static_cast<int>(MWWorld::InventoryStore::Slot_Pants) },
                { "Skirt", static_cast<int>(MWWorld::InventoryStore::Slot_Skirt) },
                { "Robe", static_cast<int>(MWWorld::InventoryStore::Slot_Robe) },
                { "LeftRing", static_cast<int>(MWWorld::InventoryStore::Slot_LeftRing) },
                { "RightRing", static_cast<int>(MWWorld::InventoryStore::Slot_RightRing) },
                { "Amulet", static_cast<int>(MWWorld::InventoryStore::Slot_Amulet) },
                { "Belt", static_cast<int>(MWWorld::InventoryStore::Slot_Belt) },
                { "CarriedRight", static_cast<int>(MWWorld::InventoryStore::Slot_CarriedRight) },
                { "CarriedLeft", static_cast<int>(MWWorld::InventoryStore::Slot_CarriedLeft) },
                { "Ammunition", static_cast<int>(MWWorld::InventoryStore::Slot_Ammunition) } });

        Native::bind(lua, "getStance", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            if (cls.isActor())
                return cls.getCreatureStats(o.ptr()).getDrawState();
            else
                throw std::runtime_error("Actor expected");
        });
        lua_getfield(lua, -1, "getStance");
        lua_setfield(lua, -2, "stance"); // for compatibility; should be removed later
        Native::bind(lua, "setStance", [](const SelfObject& self, int stance) {
            const MWWorld::Class& cls = self.ptr().getClass();
            if (!cls.isActor())
                throw std::runtime_error("Actor expected");
            auto& stats = cls.getCreatureStats(self.ptr());
            if (stance != static_cast<int>(MWMechanics::DrawState::Nothing)
                && stance != static_cast<int>(MWMechanics::DrawState::Weapon)
                && stance != static_cast<int>(MWMechanics::DrawState::Spell))
            {
                throw std::runtime_error("Incorrect stance");
            }
            MWMechanics::DrawState newDrawState = static_cast<MWMechanics::DrawState>(stance);
            if (stats.getDrawState() == newDrawState)
                return;
            if (newDrawState == MWMechanics::DrawState::Spell)
            {
                bool hasSelectedSpell;
                if (self.ptr() == MWBase::Environment::get().getWorld()->getPlayerPtr())
                    // For the player selecting spell in UI doesn't change selected spell in CreatureStats (was
                    // implemented this way to prevent changing spell during casting, probably should be refactored), so
                    // we have to handle the player separately.
                    hasSelectedSpell = !MWBase::Environment::get().getWindowManager()->getSelectedSpell().empty();
                else
                    hasSelectedSpell = !stats.getSpells().getSelectedSpell().empty();
                if (!hasSelectedSpell)
                {
                    const MWWorld::ContainerStore& store = cls.getContainerStore(self.ptr());
                    if (store.getSelectedEnchantItem() == store.end())
                        return; // No selected spell and no selected enchanted item; can't use magic stance.
                }
            }
            MWBase::MechanicsManager* mechanics = MWBase::Environment::get().getMechanicsManager();
            // We want to interrupt animation only if attack is preparing, but still is not triggered.
            // Otherwise we will get a "speedshooting" exploit, when player can skip reload animation by hitting "Toggle
            // Weapon" key twice.
            if (mechanics->isAttackPreparing(self.ptr()))
                stats.setAttackingOrSpell(false); // interrupt attack
            else if (mechanics->isAttackingOrSpell(self.ptr()))
                return; // can't be interrupted; ignore setStance
            stats.setDrawState(newDrawState);
        });

        setFunction<+[](lua_State* state) -> int {
            const auto& actor = Native::read<Object>(state, 1);
            const auto& ptr = actor.ptr();
            if (ptr.getClass().isActor())
            {
                auto& store = ptr.getClass().getContainerStore(ptr);
                const auto it = store.getSelectedEnchantItem();
                if (it != store.end())
                {
                    MWBase::Environment::get().getWorldModel()->registerPtr(*it);
                    return actor.isGObject() ? pushCachedObject(state, GObject(*it))
                                             : pushCachedObject(state, LObject(*it));
                }
            }
            lua_pushnil(state);
            return 1;
        }>(lua, "getSelectedEnchantedItem");
        Native::bind(lua, "setSelectedEnchantedItem", [context](const SelfObject& obj, Native::Value item) {
            const MWWorld::Ptr& ptr = obj.ptr();
            if (!ptr.getClass().isActor())
                return;

            EquipmentItem ei;
            if (const auto* value = readGameObject(item.lua, item.index))
            {
                ei = value->id();
            }
            else
            {
                ei = item.as<std::string>();
            }
            context.mLuaManager->addAction(
                [obj = Object(ptr), ei = std::move(ei)] { setSelectedEnchantedItem(obj.ptr(), ei); },
                "setSelectedEnchantedItemAction");
        });

        Native::bind(lua, "canMove", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getMaxSpeed(o.ptr()) > 0;
        });
        Native::bind(lua, "getRunSpeed", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getRunSpeed(o.ptr());
        });
        Native::bind(lua, "getWalkSpeed", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getWalkSpeed(o.ptr());
        });
        Native::bind(lua, "getCurrentSpeed", [](const Object& o) {
            const MWWorld::Class& cls = o.ptr().getClass();
            return cls.getCurrentSpeed(o.ptr());
        });

        // for compatibility; should be removed later
        lua_getfield(lua, -1, "getRunSpeed");
        lua_setfield(lua, -2, "runSpeed");
        lua_getfield(lua, -1, "getWalkSpeed");
        lua_setfield(lua, -2, "walkSpeed");
        lua_getfield(lua, -1, "getCurrentSpeed");
        lua_setfield(lua, -2, "currentSpeed");

        Native::bind(lua, "isOnGround",
            [](const LObject& o) { return MWBase::Environment::get().getWorld()->isOnGround(o.ptr()); });
        Native::bind(lua, "isSwimming",
            [](const LObject& o) { return MWBase::Environment::get().getWorld()->isSwimming(o.ptr()); });

        setFunction<+[](lua_State* state) -> int {
            if (const auto* object = readObjectOrCell<LObject>(state, 1))
                pushInventory(state, Inventory<LObject>{ *object });
            else
                pushInventory(state, Inventory<GObject>{ Native::read<GObject>(state, 1) });
            return 1;
        }>(lua, "inventory");
        setFunction<+[](lua_State* state) -> int {
            const auto& actor = Native::read<Object>(state, 1);
            const auto& ptr = actor.ptr();
            const auto slot = Native::read<std::optional<int>>(state, 2);
            if (!slot)
                lua_newtable(state);
            if (ptr.getClass().hasInventoryStore(ptr))
            {
                auto& store = ptr.getClass().getInventoryStore(ptr);
                const auto push = [&](int index) {
                    const auto it = store.getSlot(index);
                    if (it == store.end())
                        return false;
                    MWBase::Environment::get().getWorldModel()->registerPtr(*it);
                    if (actor.isGObject())
                        pushCachedObject(state, GObject(*it));
                    else
                        pushCachedObject(state, LObject(*it));
                    return true;
                };
                if (slot)
                {
                    if (push(*slot))
                        return 1;
                }
                else
                {
                    for (int index = 0; index < MWWorld::InventoryStore::Slots; ++index)
                        if (push(index))
                            lua_rawseti(state, -2, index);
                }
            }
            if (slot)
                lua_pushnil(state);
            return 1;
        }>(lua, "getEquipment");
        lua_getfield(lua, -1, "getEquipment");
        lua_setfield(lua, -2, "equipment"); // for compatibility; should be removed later
        Native::bind(lua, "hasEquipped", [](const Object& o, const Object& item) {
            const MWWorld::Ptr& ptr = o.ptr();
            if (!ptr.getClass().hasInventoryStore(ptr))
                return false;
            MWWorld::InventoryStore& store = ptr.getClass().getInventoryStore(ptr);
            return store.isEquipped(item.ptr());
        });
        Native::bind(lua, "setEquipment", [context](const SelfObject& obj, const Native::Table& equipment) {
            const MWWorld::Ptr& ptr = obj.ptr();
            if (!ptr.getClass().hasInventoryStore(ptr))
            {
                if (!equipment.empty())
                    throw std::runtime_error(obj.toString() + " has no equipment slots");
                return;
            }
            Equipment eqp;
            equipment.forEach([&](Native::Value key, Native::Value value) {
                const auto slot = key.as<int>();
                if (const auto* item = readGameObject(value.lua, value.index))
                    eqp[slot] = item->id();
                else
                    eqp[slot] = value.as<std::string>();
            });
            context.mLuaManager->addAction(
                [obj = Object(ptr), eqp = std::move(eqp)] { setEquipment(obj.ptr(), eqp); }, "SetEquipmentAction");
        });
        setFunction<+[](lua_State* state) -> int {
            const auto& actor = Native::read<LObject>(state, 1);
            const auto bounds = MWBase::Environment::get().getWorld()->getPathfindingAgentBounds(actor.ptr());
            lua_createtable(state, 0, 2);
            lua_pushinteger(state, static_cast<int>(bounds.mShapeType));
            lua_setfield(state, -2, "shapeType");
            LuaUtil::pushMathValue(state, Misc::Convert::toGlm(bounds.mHalfExtents));
            lua_setfield(state, -2, "halfExtents");
            return 1;
        }>(lua, "getPathfindingAgentBounds");
        Native::bind(lua, "isInActorsProcessingRange", [](const Object& o) {
            const MWWorld::Ptr player = MWMechanics::getPlayer();
            const auto& target = o.ptr();
            if (target == player)
                return true;

            if (!target.getClass().isActor())
                throw std::runtime_error("Actor expected");

            if (target.getCell()->getCell()->getWorldSpace() != player.getCell()->getCell()->getWorldSpace())
                return false;

            const int actorsProcessingRange = Settings::game().mActorsProcessingRange;
            const osg::Vec3f playerPos = player.getRefData().getPosition().asVec3();

            const float dist = (playerPos - target.getRefData().getPosition().asVec3()).length2();
            return dist <= (actorsProcessingRange * actorsProcessingRange);
        });

        Native::bind(lua, "isDead", [](const Object& o) {
            const auto& target = o.ptr();
            return target.getClass().getCreatureStats(target).isDead();
        });

        Native::bind(lua, "isDeathFinished", [](const Object& o) {
            const auto& target = o.ptr();
            return target.getClass().getCreatureStats(target).isDeathAnimationFinished();
        });

        Native::bind(lua, "getEncumbrance", [](const Object& object) -> float {
            const MWWorld::Ptr ptr = object.ptr();
            return ptr.getClass().getEncumbrance(ptr);
        });

        Native::bind(lua, "getCapacity", [](const Object& object) -> float {
            const MWWorld::Ptr ptr = object.ptr();
            return ptr.getClass().getCapacity(ptr);
        });

        Native::bind(lua, "getBarterGold", [](const Object& object) -> int {
            const MWWorld::Ptr ptr = object.ptr();
            return ptr.getClass().getCreatureStats(ptr).getGoldPool();
        });

        Native::bind(lua, "setBarterGold", [context](const Object& object, int gold) {
            if (gold < 0)
                throw std::runtime_error("Barter gold must be positive");
            if (!object.isGObject() && !object.isSelfObject())
                throw std::runtime_error("Can only be used in global scripts or in local scripts on self.");
            context.mLuaManager->addAction(
                [obj = Object(object), gold] {
                    const MWWorld::Ptr ptr = obj.ptr();
                    ptr.getClass().getCreatureStats(ptr).setGoldPool(gold);
                },
                "SetBarterGoldAction");
        });

        Native::bind(lua, "_onHit", [context](const SelfObject& self, const Native::Table& options) {
            std::map<std::string, float> damageCpp;
            options.withField("damage", [&](Native::Value damage) {
                damage.as<Native::Table>().forEach([&](Native::Value key, Native::Value value) {
                    damageCpp[key.as<std::string>()] = value.as<Misc::FiniteFloat>();
                });
            });
            std::string sourceTypeStr = options.get_or<std::string>("sourceType", "unspecified");
            MWMechanics::DamageSourceType sourceType = MWMechanics::DamageSourceType::Unspecified;
            if (sourceTypeStr == "melee")
                sourceType = MWMechanics::DamageSourceType::Melee;
            else if (sourceTypeStr == "ranged")
                sourceType = MWMechanics::DamageSourceType::Ranged;
            else if (sourceTypeStr == "magic")
                sourceType = MWMechanics::DamageSourceType::Magical;
            std::string_view ammoId = options.get_or<std::string_view>("ammo", {});
            ESM::RefId weaponId = ESM::RefId::deserializeText(ammoId);
            if (weaponId.empty())
            {
                if (std::optional<Object> weapon = options.get<std::optional<Object>>("weapon"))
                {
                    MWWorld::Ptr weaponPtr = weapon->ptrOrEmpty();
                    if (!weaponPtr.isEmpty())
                        weaponId = weaponPtr.getCellRef().getRefId();
                }
            }

            context.mLuaManager->addAction(
                [self = Object(self), damages = std::move(damageCpp),
                    attacker = options.get<std::optional<Object>>("attacker"), weaponId,
                    successful = options.get<bool>("successful"), sourceType = sourceType] {
                    MWWorld::Ptr attackerPtr;
                    MWWorld::Ptr weaponPtr;
                    if (attacker)
                        attackerPtr = attacker->ptr();
                    self.ptr().getClass().onHit(self.ptr(), damages, weaponId, attackerPtr, successful, sourceType);
                },
                "HitAction");
        });

        Native::bind(lua, "setKnockedDown", [context](const Object& object, bool value) {
            if (!object.isGObject() && !object.isSelfObject())
                throw std::runtime_error("Can only be used in global scripts or in local scripts on self.");
            context.mLuaManager->addAction(
                [obj = Object(object), value] {
                    const MWWorld::Ptr ptr = obj.ptr();
                    ptr.getClass().getCreatureStats(ptr).setKnockedDown(value);
                },
                "SetKnockedDownAction");
        });

        Native::bind(lua, "getKnockedDown", [](const Object& object) {
            const MWWorld::Ptr ptr = object.ptr();
            return ptr.getClass().getCreatureStats(ptr).getKnockedDown();
        });

        Native::bind(lua, "setHitRecovery", [context](const Object& object, bool value) {
            if (!object.isGObject() && !object.isSelfObject())
                throw std::runtime_error("Can only be used in global scripts or in local scripts on self.");
            context.mLuaManager->addAction(
                [obj = Object(object), value] {
                    const MWWorld::Ptr ptr = obj.ptr();
                    ptr.getClass().getCreatureStats(ptr).setHitRecovery(value);
                },
                "SetHitRecoveryAction");
        });

        Native::bind(lua, "getHitRecovery", [](const Object& object) {
            const MWWorld::Ptr ptr = object.ptr();
            return ptr.getClass().getCreatureStats(ptr).getHitRecovery();
        });

        addActorStatsBindings(lua, context);
        addActorMagicBindings(lua, context);
    }
}
