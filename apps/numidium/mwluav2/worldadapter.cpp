#include "worldadapter.hpp"
#include "inventoryadapter.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/doorstate.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/worldmodel.hpp"

#include <components/esm3/loadgmst.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/luav2/content.hpp>

namespace LuaV2
{
    namespace
    {
        using MWWorld::ConstPtr;

        Kind classify(const ConstPtr& ptr)
        {
            switch (ptr.getType())
            {
                case ESM::REC_NPC_:
                    return Kind::NPC;
                case ESM::REC_CREA:
                    return Kind::Creature;
                case ESM::REC_DOOR:
                    return Kind::Door;
                case ESM::REC_ACTI:
                    return Kind::Activator;
                case ESM::REC_CONT:
                    return Kind::Container;
                case ESM::REC_STAT:
                    return Kind::Static;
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
                    return ptr.getClass().isItem(ptr) ? Kind::Item : Kind::WorldObject;
            }
        }

        MorrowindActor actorData(const ConstPtr& ptr)
        {
            MorrowindActor data;
            data.mServices = ptr.getClass().getServices(ptr);
            if (ptr.getType() == ESM::REC_NPC_)
            {
                const auto& npc = *ptr.get<ESM::NPC>()->mBase;
                if (!npc.mFaction.empty())
                    data.mFaction = npc.mFaction.serializeText();
                data.mFactionRank = npc.getFactionRank();
                data.mClass = npc.mClass.serializeText();
                data.mRace = npc.mRace.serializeText();
                data.mBaseDisposition = npc.mNpdt.mDisposition;
                data.mOffersTravel = !npc.getTransport().empty();
            }
            else
                data.mOffersTravel = !ptr.get<ESM::Creature>()->mBase->getTransport().empty();
            return data;
        }

        std::string cellId(const MWWorld::CellStore& store)
        {
            return "cell:" + store.getCell()->getId().serializeText();
        }

        bool isOpen(const ConstPtr& ptr)
        {
            const auto state = ptr.getClass().getDoorState(ptr);
            if (state != MWWorld::DoorState::Idle)
                return state == MWWorld::DoorState::Opening;
            return ptr.getRefData().getPosition().rot[2] != ptr.getCellRef().getPosition().rot[2];
        }

        void readTransform(ObjectState& state, const ConstPtr& ptr)
        {
            const auto& transform = ptr.getRefData().getPosition();
            state.mPosition = { transform.pos[0], transform.pos[1], transform.pos[2] };
            state.mRotation = { transform.rot[0], transform.rot[1], transform.rot[2] };
            state.mOpen = state.mKind == Kind::Door && isOpen(ptr);
        }

        void updateTransform(World& world, const ConstPtr& ptr, const ObjectState& current)
        {
            ObjectState transform;
            transform.mKind = current.mKind;
            readTransform(transform, ptr);
            if (current.mPosition == transform.mPosition && current.mRotation == transform.mRotation
                && current.mOpen == transform.mOpen)
                return;
            auto state = current;
            state.mPosition = transform.mPosition;
            state.mRotation = transform.mRotation;
            state.mOpen = transform.mOpen;
            world.put(std::move(state));
        }
    }

    std::shared_ptr<World> WorldAdapter::createWorld()
    {
        auto world = std::make_shared<World>();
        world->mNativeItemUse = true;
        world->mCast = [](const Physics::Query& query) {
            return MWBase::Environment::get().getWorld()->getRayCasting()->castWorld(query);
        };
        for (const auto& setting : MWBase::Environment::get().getESMStore()->get<ESM::GameSetting>())
            addGameSetting(*world, setting);
        world->mExecuteInventory
            = [this, graph = world.get()](std::string_view actor, const InventoryRequest& request, bool privileged) {
                  return executeInventory(*graph, actor, request, privileged);
              };
        world->setDoorWriter(
            [this, graph = world.get()](const ObjectState& state, bool open) { setDoorOpen(*graph, state, open); });
        return world;
    }

    void WorldAdapter::setDoorOpen(World& world, const ObjectState& state, bool open)
    {
        auto& env = MWBase::Environment::get();
        const auto ptr = env.getWorldModel()->getPtr(mMoving.at(state.mId));
        if (ptr.isEmpty() || !ptr.isInCell() || !env.getWorldScene()->isCellActive(*ptr.getCell())
            || !ptr.getRefData().isEnabled() || ptr.getBase()->isDeleted() || ptr.getCellRef().getTeleport()
            || ptr.getCellRef().isLocked() || !ptr.getCellRef().getTrap().empty()
            || !ptr.getClass().getScript(ptr).empty())
            throw std::runtime_error("Only active, unlocked, unscripted swinging doors can be changed");
        env.getWorld()->activateDoor(ptr, open ? MWWorld::DoorState::Opening : MWWorld::DoorState::Closing);
        updateTransform(world, ptr, state);
    }

    MWWorld::Ptr WorldAdapter::resolve(const ObjectState& object) const
    {
        const auto reference = mReferences.find(object.mId);
        if (reference == mReferences.end())
            return {};
        return MWBase::Environment::get().getWorldModel()->getPtr(reference->second);
    }

    void WorldAdapter::update(World& world, const std::string& character)
    {
        auto& env = MWBase::Environment::get();
        const auto& cells = env.getWorldScene()->getActiveCells();
        const auto& model = *env.getWorldModel();
        const auto player = env.getWorld()->getPlayerPtr();
        const auto actorId = player.getCellRef().getRefNum().toString();
        if (mCells == cells && mRevision == model.getPtrRegistryRevision() && world.find(actorId))
        {
            for (const auto& [id, ref] : mMoving)
            {
                const auto ptr = model.getPtr(ref);
                if (!ptr.isEmpty() && ptr.isInCell() && !ptr.getBase()->isDeleted())
                    updateTransform(world, ptr, world.find(id)->mState);
            }
            syncInventory(world);
            return;
        }

        mCells = cells;
        mMoving.clear();
        mReferences.clear();
        std::set<std::string, std::less<>> active;
        const auto addObject = [&](const ConstPtr& ptr) {
            const auto ref = ptr.getCellRef().getRefNum();
            if (!ref.isSet() || ptr.getBase()->isDeleted())
                return true;
            std::string parent;
            if (ptr.isInCell())
                parent = cellId(*ptr.getCell());
            else
                return true;
            const auto id = ref.toString();
            const auto record = "record:" + ptr.getCellRef().getRefId().serializeText();
            const auto kind = classify(ptr);
            const std::string name(ptr.getClass().getName(ptr));
            const bool needsRecord = !world.find(record);
            if (needsRecord && isA(kind, "Item"))
                world.put(readNativeItemRecord(ptr, record));
            else if (needsRecord)
            {
                ObjectState base{ .mId = record,
                    .mKind = Kind::Record,
                    .mName = name,
                    .mModel = std::string(ptr.getClass().getModel(ptr).value()) };
                if (kind == Kind::Door)
                {
                    const auto& door = *ptr.get<ESM::Door>()->mBase;
                    base.mAttributes["OpenSoundId"] = door.mOpenSound.serializeText();
                    base.mAttributes["CloseSoundId"] = door.mCloseSound.serializeText();
                }
                world.put(std::move(base));
            }
            ObjectState state{
                .mId = id, .mKind = kind, .mName = name, .mParent = std::move(parent), .mRecord = record
            };
            if (kind == Kind::Door && ptr.getCellRef().getTeleport())
            {
                state.mAttributes["Teleport"] = true;
                state.mAttributes["DestinationCellId"] = ptr.getCellRef().getDestCell().serializeText();
            }
            if (kind == Kind::NPC || kind == Kind::Creature)
                state.mMorrowind = actorData(ptr);
            if (isA(kind, "Item"))
                state.mStack = readNativeStack(ptr);
            if (state.mStack || kind == Kind::Container || kind == Kind::Door)
            {
                if (!ptr.getCellRef().getFaction().empty())
                    state.mAttributes["OwnerRank"] = double(ptr.getCellRef().getFactionRank());
                if (!ptr.getCellRef().getGlobalVariable().empty())
                    state.mAttributes["OwnerGlobal"] = ptr.getCellRef().getGlobalVariable();
            }
            if (kind == Kind::Container || kind == Kind::Door)
            {
                state.mAttributes["Locked"] = ptr.getCellRef().isLocked();
                state.mAttributes["LockLevel"] = double(ptr.getCellRef().getLockLevel());
                state.mAttributes["Trapped"] = !ptr.getCellRef().getTrap().empty();
                state.mAttributes["Owner"]
                    = ptr.getCellRef().getOwner().empty() ? std::string{} : ptr.getCellRef().getOwner().serializeText();
                state.mAttributes["Faction"] = ptr.getCellRef().getFaction().empty()
                    ? std::string{}
                    : ptr.getCellRef().getFaction().serializeText();
            }
            mReferences[id] = ref;
            if (kind == Kind::Container || isA(kind, "Actor"))
            {
                const auto bag = "inventory:" + id;
                active.insert(bag);
                if (!world.find(bag))
                    world.put({ .mId = bag, .mKind = Kind::Inventory, .mParent = id });
                if (kind != Kind::Container)
                {
                    const auto gear = "equipment:" + id;
                    active.insert(gear);
                    if (!world.find(gear))
                        world.put({ .mId = gear, .mKind = Kind::Equipment, .mParent = id });
                }
            }
            readTransform(state, ptr);
            world.put(std::move(state));
            active.insert(id);
            if (kind == Kind::Door || isA(kind, "Actor"))
                mMoving.emplace(id, ref);
            return true;
        };
        for (const auto* cell : cells)
        {
            const auto id = cellId(*cell);
            active.insert(id);
            world.put({ .mId = id, .mKind = Kind::Cell, .mName = std::string(cell->getCell()->getNameId()) });
            cell->forEachConst(addObject);
        }
        addObject(player);

        world.addPlayer("player:1", character, actorId, std::string(player.getClass().getName(player)));
        std::vector<std::string> removed;
        for (const auto& [id, object] : world.objects())
        {
            const auto kind = object->mState.mKind;
            if ((kind == Kind::Cell || kind == Kind::Inventory || kind == Kind::Equipment || isA(kind, "WorldObject"))
                && !active.contains(id) && !mStacks.contains(id))
                removed.push_back(id);
        }
        for (const auto& id : removed)
            world.remove(id);
        syncInventory(world);
        mRevision = model.getPtrRegistryRevision();
    }
}
