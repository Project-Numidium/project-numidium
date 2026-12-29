#include "objectbindings.hpp"
#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>

#include <limits>

#include <components/esm3/loadfact.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/shapes/box.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/lua/util.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/mathutil.hpp>

#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/localscripts.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/worldmodel.hpp"

#include "../mwrender/renderingmanager.hpp"

#include "../mwmechanics/creaturestats.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "collectionbindings.hpp"
#include "luaevents.hpp"
#include "luamanagerimp.hpp"
#include "types/types.hpp"

namespace MWLua
{

    namespace
    {
        template <class Obj>
        constexpr const char* listType()
        {
            return std::is_same_v<Obj, LObject> ? "LObjectList" : "GObjectList";
        }

        template <class Obj>
        constexpr const char* inventoryType()
        {
            return std::is_same_v<Obj, LObject> ? "LInventory" : "GInventory";
        }

        MWWorld::CellStore* findCell(lua_State* lua, int index, const Misc::Vec3f& pos)
        {
            MWWorld::WorldModel* wm = MWBase::Environment::get().getWorldModel();
            MWWorld::CellStore* cell;
            if (const auto* value = readGlobalCell(lua, index))
                cell = value->mStore;
            else
            {
                const auto name = LuaUtil::Binding::checkString(lua, index);
                if (name.empty())
                    cell = nullptr; // default exterior worldspace
                else
                    cell = &wm->getCell(name);
            }
            if (cell != nullptr && !cell->isExterior())
                return cell;
            const ESM::RefId worldspace
                = cell == nullptr ? ESM::Cell::sDefaultWorldspaceId : cell->getCell()->getWorldSpace();
            return &wm->getExterior(ESM::positionToExteriorCellLocation(pos.x(), pos.y(), worldspace));
        }

        ESM::Position toPos(const Misc::Vec3f& pos, const Misc::Vec3f& rot)
        {
            ESM::Position esmPos;
            static_assert(sizeof(esmPos) == sizeof(Misc::Vec3f) * 2);
            std::memcpy(esmPos.pos, &pos, sizeof(Misc::Vec3f));
            std::memcpy(esmPos.rot, &rot, sizeof(Misc::Vec3f));
            return esmPos;
        }

        void teleportPlayer(
            MWWorld::CellStore* destCell, const Misc::Vec3f& pos, const Misc::Vec3f& rot, bool placeOnGround)
        {
            MWBase::World* world = MWBase::Environment::get().getWorld();
            MWWorld::Ptr ptr = world->getPlayerPtr();
            auto& stats = ptr.getClass().getCreatureStats(ptr);
            stats.land(true);
            stats.setTeleported(true);
            world->getPlayer().setTeleported(true);
            bool differentCell = ptr.getCell() != destCell;
            world->changeToCell(destCell->getCell()->getId(), toPos(pos, rot), false, differentCell);
            MWWorld::Ptr newPtr = world->getPlayerPtr();
            world->moveObject(newPtr, pos);
            world->rotateObject(newPtr, rot);
            if (placeOnGround)
                world->adjustPosition(newPtr, true);
            MWBase::Environment::get().getLuaManager()->objectTeleported(newPtr);
        }

        void teleportNotPlayer(const MWWorld::Ptr& ptr, MWWorld::CellStore* destCell, const Misc::Vec3f& pos,
            const Misc::Vec3f& rot, bool placeOnGround)
        {
            MWBase::World* world = MWBase::Environment::get().getWorld();
            MWWorld::WorldModel* wm = MWBase::Environment::get().getWorldModel();
            const MWWorld::Class& cls = ptr.getClass();
            if (cls.isActor())
            {
                auto& stats = cls.getCreatureStats(ptr);
                stats.land(false);
                stats.setTeleported(true);
            }
            const MWWorld::CellStore* srcCell = ptr.getCell();
            MWWorld::Ptr newPtr;
            if (srcCell == &wm->getDraftCell())
            {
                newPtr = cls.moveToCell(ptr, *destCell, toPos(pos, rot));
                ptr.getCellRef().unsetRefNum();
                ptr.getRefData().setLuaScripts(nullptr);
                ptr.getCellRef().setCount(0);
                ESM::RefId script = cls.getScript(newPtr);
                if (!script.empty())
                    world->getLocalScripts().add(script, newPtr);
                world->addContainerScripts(newPtr, newPtr.getCell());
            }
            else
            {
                newPtr = world->moveObject(ptr, destCell, pos);
                if (srcCell == destCell)
                {
                    ESM::RefId script = cls.getScript(newPtr);
                    if (!script.empty())
                        world->getLocalScripts().add(script, newPtr);
                }
                world->rotateObject(newPtr, rot, MWBase::RotationFlag_none);
            }
            if (placeOnGround)
                world->adjustPosition(newPtr, true);
            if (cls.isDoor())
            { // Change "original position and rotation" because without it teleported animated doors don't work
              // properly.
                newPtr.getCellRef().setPosition(newPtr.getRefData().getPosition());
            }
            if (!newPtr.getRefData().isEnabled())
                world->enable(newPtr);
            MWBase::Environment::get().getLuaManager()->objectTeleported(newPtr);
        }

        template <typename ObjT>
        using Cell = std::conditional_t<std::is_same_v<ObjT, LObject>, LCell, GCell>;

        Misc::Vec3f toEulerRotation(lua_State* lua, int index, bool isActor)
        {
            if (const auto q = LuaUtil::readMathValue<LuaUtil::TransformQ>(lua, index))
                return isActor ? Misc::toEulerAnglesXZ(q->mQ) : Misc::toEulerAnglesZYX(q->mQ);
            if (const auto m = LuaUtil::readMathValue<LuaUtil::TransformM>(lua, index))
                return isActor ? Misc::toEulerAnglesXZ(m->mM) : Misc::toEulerAnglesZYX(m->mM);
            throw std::runtime_error("Expected a transform");
        }

        Misc::Rotation toQuat(const ESM::Position& pos, bool isActor)
        {
            if (isActor)
                return Misc::Rotation(pos.rot[0], Misc::Vec3f(-1, 0, 0))
                    * Misc::Rotation(pos.rot[2], Misc::Vec3f(0, 0, -1));
            else
                return Misc::Convert::makeRotation(pos.rot);
        }

        template <class Obj>
        constexpr const char* ownerType()
        {
            return std::is_same_v<Obj, LObject> ? "LOwner" : "GOwner";
        }

        template <class Obj>
        void pushOwner(lua_State* lua, const Obj& object)
        {
            using namespace LuaUtil::Binding;
            using Value = Owner<Obj>;
            if (luaL_newmetatable(lua, ownerType<Obj>()))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& owner = *static_cast<const Value*>(luaL_checkudata(state, 1, ownerType<Obj>()));
                    pushString(state, "Owner[" + owner.mObj.toString() + "]");
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto& owner = *static_cast<const Value*>(luaL_checkudata(state, 1, ownerType<Obj>()));
                    const auto key = checkString(state, 2);
                    if (key == "recordId")
                        LuaUtil::pushRefId(state, owner.mObj.ptr().getCellRef().getOwner());
                    else if (key == "factionId")
                        LuaUtil::pushRefId(state, owner.mObj.ptr().getCellRef().getFaction());
                    else if (key == "factionRank")
                    {
                        const int rank = owner.mObj.ptr().getCellRef().getFactionRank();
                        if (rank < 0)
                            lua_pushnil(state);
                        else
                            lua_pushnumber(state, static_cast<lua_Number>(LuaUtil::toLuaIndex(rank)));
                    }
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
                setFunction<+[](lua_State* state) -> int {
                    const auto& owner = *static_cast<const Value*>(luaL_checkudata(state, 1, ownerType<Obj>()));
                    const auto key = checkString(state, 2);
                    if (key != "recordId" && key != "factionId" && key != "factionRank")
                        throw std::runtime_error("Unknown owner property");
                    if constexpr (std::is_same_v<Obj, LObject>)
                    {
                        if (!owner.mObj.isSelfObject())
                            throw std::runtime_error("Local scripts can set ownership only on self");
                    }

                    auto& reference = owner.mObj.ptr().getCellRef();
                    if (key == "factionRank")
                    {
                        const auto rank = lua_isnil(state, 3) ? 0 : checkNumber(state, 3);
                        if (!(rank >= static_cast<lua_Number>(std::numeric_limits<int>::min())
                                && rank <= static_cast<lua_Number>(std::numeric_limits<int>::max()) + 1)
                            || std::trunc(rank) != rank)
                            throw std::runtime_error("Expected an integer faction rank");
                        reference.setFactionRank(static_cast<int>(std::max<lua_Number>(0, rank - 1)));
                    }
                    else
                    {
                        const bool unset = lua_isnil(state, 3);
                        const auto id = unset ? ESM::RefId() : ESM::RefId::deserializeText(checkString(state, 3));
                        const auto& store = *MWBase::Environment::get().getESMStore();
                        if (key == "recordId")
                        {
                            if (!unset && !store.get<ESM::NPC>().search(id))
                                throw std::runtime_error("Invalid owner record id");
                            reference.setOwner(id);
                        }
                        else
                        {
                            if (!unset && !store.get<ESM::Faction>().search(id))
                                throw std::runtime_error("Invalid owner faction id");
                            reference.setFaction(id);
                        }
                    }
                    return 0;
                }>(lua, "__newindex");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, ownerType<Obj>(), Value{ object });
        }

        using namespace LuaUtil::Binding;

        const Context& objectContext(lua_State* lua)
        {
            return *static_cast<const Context*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        template <int (*Function)(lua_State*)>
        void setContextFunction(lua_State* lua, const Context& context, const char* name)
        {
            static_assert(std::is_trivially_destructible_v<Context>);
            std::construct_at(static_cast<Context*>(lua_newuserdata(lua, sizeof(Context))), context);
            setFunction<Function>(lua, name, 1);
        }

        using DelayedRemovalFn = std::function<void(MWWorld::Ptr)>;
        std::optional<DelayedRemovalFn> removeItems(const MWWorld::Ptr ptr, int countToRemove)
        {
            int rawCount = ptr.getCellRef().getCount(false);
            int currentCount = std::abs(rawCount);
            int signedCountToRemove = (rawCount < 0 ? -1 : 1) * countToRemove;

            if (countToRemove <= 0 || countToRemove > currentCount)
                throw std::runtime_error(
                    "Can't remove " + std::to_string(countToRemove) + " of " + std::to_string(currentCount) + " items");
            ptr.getCellRef().setCount(rawCount - signedCountToRemove); // Immediately change count
            if (!ptr.getContainerStore() && currentCount > countToRemove)
                return std::nullopt;
            // Delayed action to trigger side effects
            return [signedCountToRemove](MWWorld::Ptr p) {
                // Restore the original count
                p.getCellRef().setCount(p.getCellRef().getCount(false) + signedCountToRemove);
                // And now remove properly
                if (p.getContainerStore())
                    p.getContainerStore()->remove(p, std::abs(signedCountToRemove), false);
                else
                {
                    MWBase::Environment::get().getWorld()->disable(p);
                    MWBase::Environment::get().getWorld()->deleteObject(p);
                }
            };
        }

        template <class Obj>
        void setObjectBindings(lua_State* lua, const Context& context)
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& lhs = checkObjectOrCell<Obj>(state, 1);
                constexpr const char* type = std::is_same_v<Obj, LObject> ? localObjectType : globalObjectType;
                const auto* rhs = static_cast<const Obj*>(testUserdata(state, 2, type));
                lua_pushboolean(state, rhs && lhs.id() == rhs->id());
                return 1;
            }>(lua, "__eq");
            setFunction<+[](lua_State* state) -> int {
                pushString(state, checkObjectOrCell<Obj>(state, 1).toString());
                return 1;
            }>(lua, "__tostring");

            lua_createtable(lua, 0, 11);
            setFunction<+[](lua_State* state) -> int {
                lua_pushboolean(state, !checkObjectOrCell<Obj>(state, 1).ptrOrEmpty().isEmpty());
                return 1;
            }>(lua, "isValid");
            setFunction<+[](lua_State* state) -> int {
                const auto& obj = checkObjectOrCell<Obj>(state, 1);
                auto* rendering = MWBase::Environment::get().getWorld()->getRenderingManager();
                const Misc::Boundsf bounds = rendering->getCullSafeBoundingBox(obj.ptr());
                const auto center = Misc::Convert::toGlm(bounds.center());
                LuaUtil::pushMathValue(state, LuaUtil::Box{ center, Misc::Convert::toGlm(bounds.mMax) - center });
                return 1;
            }>(lua, "getBoundingBox");
            setContextFunction<+[](lua_State* state) -> int {
                const auto& dest = checkObjectOrCell<Obj>(state, 1);
                const auto& context = objectContext(state);
                const auto name = checkString(state, 2);
                context.mLuaEvents->addLocalEvent(
                    { dest.id(), std::string(name), LuaUtil::serialize(state, 3, context.mSerializer) });
                return 0;
            }>(lua, context, "sendEvent");
            setFunction<+[](lua_State* state) -> int {
                const auto& object = checkObjectOrCell<Obj>(state, 1);
                const auto& actor = checkObjectOrCell<Obj>(state, 2);
                const auto& actorPtr = actor.ptr();
                const auto type = actorPtr.getType();
                if (type != ESM::REC_CREA && type != ESM::REC_NPC_)
                    throw std::runtime_error(
                        "The argument of `activateBy` must be an actor who activates the object. Got: "
                        + actor.toString());
                MWBase::Environment::get().getLuaManager()->objectActivated(object.ptr(), actorPtr);
                return 0;
            }>(lua, "activateBy");

            if constexpr (std::is_same_v<Obj, GObject>)
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    object.ptr().getRefData().setChanged(checkBoolean(state, 2));
                    return 0;
                }>(lua, "setSaveState");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const float scale = static_cast<float>(checkNumber(state, 2));
                    objectContext(state).mLuaManager->addAction(
                        [object, scale] { MWBase::Environment::get().getWorld()->scaleObject(object.ptr(), scale); });
                    return 0;
                }>(lua, context, "setScale");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto& context = objectContext(state);
                    const auto path = checkString(state, 2);
                    const auto& cfg = context.mLua->getConfiguration();
                    const auto id = cfg.findId(VFS::Path::Normalized(path));
                    if (!id)
                        throw std::runtime_error("Unknown script: " + std::string(path));
                    if (!(cfg[*id].mFlags & ESM::LuaScriptCfg::sCustom))
                        throw std::runtime_error(
                            "Script without CUSTOM tag can not be added dynamically: " + std::string(path));
                    if (object.ptr().getType() == ESM::REC_STAT)
                        throw std::runtime_error("Attaching scripts to Static is not allowed: " + std::string(path));
                    if (!lua_isnoneornil(state, 3) && !lua_istable(state, 3))
                        throw std::runtime_error("Script initialization data must be a table");
                    context.mLuaManager->addCustomLocalScript(object.ptr(), *id,
                        lua_isnoneornil(state, 3) ? cfg[*id].mInitializationData
                                                  : LuaUtil::serialize(state, 3, context.mSerializer));
                    return 0;
                }>(lua, context, "addScript");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto path = checkString(state, 2);
                    const auto& cfg = objectContext(state).mLua->getConfiguration();
                    const auto id = cfg.findId(VFS::Path::Normalized(path));
                    const auto* scripts = id ? object.ptr().getRefData().getLuaScripts() : nullptr;
                    lua_pushboolean(state, scripts && scripts->hasScript(*id));
                    return 1;
                }>(lua, context, "hasScript");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto path = checkString(state, 2);
                    const auto& cfg = objectContext(state).mLua->getConfiguration();
                    const auto id = cfg.findId(VFS::Path::Normalized(path));
                    if (!id)
                        throw std::runtime_error("Unknown script: " + std::string(path));
                    const auto& ptr = object.ptr();
                    auto* scripts = ptr.getRefData().getLuaScripts();
                    if (!scripts || !scripts->hasScript(*id))
                        throw std::runtime_error("There is no script " + std::string(path) + " on " + ptr.toString());
                    if (scripts->getAutoStartConf().count(*id) > 0)
                        throw std::runtime_error("Autostarted script can not be removed: " + std::string(path));
                    scripts->removeScript(*id);
                    return 0;
                }>(lua, context, "removeScript");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto& context = objectContext(state);
                    const int count
                        = lua_isnoneornil(state, 2) ? object.ptr().getCellRef().getCount() : checkInteger(state, 2);
                    std::optional<DelayedRemovalFn> delayed = removeItems(object.ptr(), count);
                    if (delayed.has_value())
                        context.mLuaManager->addAction([fn = *delayed, object] { fn(object.ptr()); });
                    return 0;
                }>(lua, context, "remove");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto& context = objectContext(state);
                    const int count = checkInteger(state, 2);
                    // Doesn't matter which cell to use because the new instance will be in disabled state.
                    MWWorld::CellStore* cell = MWBase::Environment::get().getWorldScene()->getCurrentCell();

                    const MWWorld::Ptr& ptr = object.ptr();
                    MWWorld::Ptr splitted = ptr.getClass().copyToCell(ptr, *cell, count);
                    splitted.getRefData().disable();

                    std::optional<DelayedRemovalFn> delayedRemovalFn = removeItems(ptr, count);
                    if (delayedRemovalFn.has_value())
                        context.mLuaManager->addAction([fn = *delayedRemovalFn, object] { fn(object.ptr()); });

                    return pushCachedObject(state, GObject(splitted));
                }>(lua, context, "split");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto& context = objectContext(state);
                    const MWWorld::Ptr& ptr = object.ptr();
                    int count = ptr.getCellRef().getCount();
                    MWWorld::Ptr destPtr;
                    if (const auto* dest = readObjectOrCell<GObject>(state, 2))
                        destPtr = dest->ptr();
                    else
                    {
                        const auto* inventory
                            = static_cast<const Inventory<GObject>*>(testUserdata(state, 2, inventoryType<GObject>()));
                        if (!inventory)
                            throw std::runtime_error("Expected a GameObject or inventory");
                        destPtr = inventory->mObj.ptr();
                    }
                    destPtr.getClass().getContainerStore(destPtr); // raises an error if there is no container store

                    std::optional<DelayedRemovalFn> delayedRemovalFn = removeItems(ptr, count);
                    context.mLuaManager->addAction([item = object, count, cont = GObject(destPtr), delayedRemovalFn] {
                        const MWWorld::Ptr& oldPtr = item.ptr();
                        auto& refData = oldPtr.getCellRef();
                        refData.setCount(count); // temporarily undo removal to run ContainerStore::add
                        oldPtr.getRefData().enable();
                        cont.ptr().getClass().getContainerStore(cont.ptr()).add(oldPtr, count, false);
                        refData.setCount(0);
                        if (delayedRemovalFn.has_value())
                            (*delayedRemovalFn)(oldPtr);
                    });
                    return 0;
                }>(lua, context, "moveInto");
                setContextFunction<+[](lua_State* state) -> int {
                    const auto& object = checkObjectOrCell<GObject>(state, 1);
                    const auto& context = objectContext(state);
                    const auto vector = LuaUtil::readMathValue<glm::vec3>(state, 3);
                    if (!vector)
                        throw std::runtime_error("Expected a vector position");
                    const Misc::Vec3f pos = Misc::Convert::fromGlm(*vector);
                    MWWorld::CellStore* cell = findCell(state, 2, pos);
                    MWWorld::Ptr ptr = object.ptr();
                    int count = ptr.getCellRef().getCount();
                    if (count == 0)
                        throw std::runtime_error("Object is either removed or already in the process of teleporting");
                    Misc::Vec3f rot = ptr.getRefData().getPosition().asRotationVec3();
                    bool placeOnGround = false;
                    const bool isActor = ptr.getClass().isActor();
                    if (lua_istable(state, 4))
                    {
                        lua_getfield(state, 4, "rotation");
                        if (!lua_isnil(state, -1))
                            rot = toEulerRotation(state, -1, isActor);
                        lua_pop(state, 1);
                        lua_getfield(state, 4, "onGround");
                        if (!lua_isnil(state, -1))
                            placeOnGround = checkBoolean(state, -1);
                        lua_pop(state, 1);
                    }
                    else if (!lua_isnoneornil(state, 4))
                        rot = toEulerRotation(state, 4, isActor);
                    if (ptr.getContainerStore())
                    {
                        DelayedRemovalFn delayedRemovalFn = *removeItems(ptr, count);
                        context.mLuaManager->addAction(
                            [object, cell, pos, rot, count, delayedRemovalFn = std::move(delayedRemovalFn),
                                placeOnGround] {
                                MWWorld::Ptr oldPtr = object.ptr();
                                oldPtr.getCellRef().setCount(count);
                                MWWorld::Ptr newPtr = oldPtr.getClass().moveToCell(oldPtr, *cell);
                                oldPtr.getCellRef().setCount(0);
                                newPtr.getRefData().disable();
                                teleportNotPlayer(newPtr, cell, pos, rot, placeOnGround);
                                delayedRemovalFn(oldPtr);
                            },
                            "TeleportFromContainerAction");
                    }
                    else if (ptr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                        context.mLuaManager->addTeleportPlayerAction(
                            [cell, pos, rot, placeOnGround] { teleportPlayer(cell, pos, rot, placeOnGround); });
                    else
                    {
                        ptr.getCellRef().setCount(0);
                        context.mLuaManager->addAction(
                            [object, cell, pos, rot, count, placeOnGround] {
                                object.ptr().getCellRef().setCount(count);
                                teleportNotPlayer(object.ptr(), cell, pos, rot, placeOnGround);
                            },
                            "TeleportAction");
                    }
                    return 0;
                }>(lua, context, "teleport");
            }

            pushTypeToPackageTable(lua);
            setFunction<+[](lua_State* state) -> int {
                const auto& object = checkObjectOrCell<Obj>(state, 1);
                const auto key = checkString(state, 2);
                if (key == "id")
                    pushString(state, object.id().toString());
                else if (key == "contentFile")
                {
                    const int index = object.id().mContentFile;
                    const auto& files = MWBase::Environment::get().getWorld()->getContentFiles();
                    if (index < 0 || static_cast<std::size_t>(index) >= files.size())
                        lua_pushnil(state);
                    else
                        pushString(state, Misc::StringUtils::lowerCase(files[index]));
                }
                else if (key == "recordId")
                    pushString(state, object.ptr().getCellRef().getRefId().serializeText());
                else if (key == "globalVariable")
                {
                    const auto value = object.ptr().getCellRef().getGlobalVariable();
                    LuaUtil::pushRefId(state, value.empty() ? ESM::RefId() : ESM::RefId::stringRefId(value));
                }
                else if (key == "cell" || key == "startingCell")
                {
                    const auto& ptr = object.ptr();
                    const auto world = MWBase::Environment::get().getWorldModel();
                    if (ptr.isInCell() && ptr.getCell() != &world->getDraftCell())
                    {
                        auto* cell = key == "cell" ? ptr.getCell() : ptr.getCell()->getOriginCell(ptr);
                        pushCachedObject(state, Cell<Obj>{ cell });
                    }
                    else
                        lua_pushnil(state);
                }
                else if (key == "parentContainer")
                {
                    const auto& ptr = object.ptr();
                    if (auto* container = ptr.getContainerStore())
                        pushCachedObject(state, Obj(container->getPtr()));
                    else
                        lua_pushnil(state);
                }
                else if (key == "position")
                    LuaUtil::pushMathValue(
                        state, Misc::Convert::toGlm(object.ptr().getRefData().getPosition().asVec3()));
                else if (key == "startingPosition")
                    LuaUtil::pushMathValue(
                        state, Misc::Convert::toGlm(object.ptr().getCellRef().getPosition().asVec3()));
                else if (key == "rotation" || key == "startingRotation")
                {
                    const auto& ptr = object.ptr();
                    const auto& position
                        = key == "rotation" ? ptr.getRefData().getPosition() : ptr.getCellRef().getPosition();
                    LuaUtil::pushMathValue(
                        state, LuaUtil::TransformQ{ Misc::Convert::toGlm(toQuat(position, ptr.getClass().isActor())) });
                }
                else if (key == "scale")
                    lua_pushnumber(state, object.ptr().getCellRef().getScale());
                else if (key == "count")
                    lua_pushinteger(state, object.ptr().getCellRef().getCount());
                else if (key == "type")
                {
                    lua_pushnumber(state, getLiveCellRefType(object.ptr().mRef));
                    lua_rawget(state, lua_upvalueindex(2));
                }
                else if (key == "saveState")
                    lua_pushboolean(state, object.ptr().getRefData().hasChanged());
                else if (key == "enabled")
                    lua_pushboolean(state, object.ptr().getRefData().isEnabled());
                else if (key == "owner")
                    pushOwner(state, object);
                else
                {
                    lua_pushvalue(state, 2);
                    lua_rawget(state, lua_upvalueindex(1));
                }
                return 1;
            }>(lua, "__index", 2);

            setContextFunction<+[](lua_State* state) -> int {
                if constexpr (std::is_same_v<Obj, GObject>)
                {
                    if (checkString(state, 2) == "enabled")
                    {
                        const auto& object = checkObjectOrCell<GObject>(state, 1);
                        const bool enable = checkBoolean(state, 3);
                        if (enable && object.ptr().mRef->isDeleted())
                            throw std::runtime_error("Object is removed");
                        objectContext(state).mLuaManager->addAction([object, enable] {
                            const auto& ptr = object.ptr();
                            if (ptr.mRef->isDeleted())
                                return;
                            if (ptr.isInCell())
                            {
                                const auto world = MWBase::Environment::get().getWorld();
                                if (enable)
                                    world->enable(ptr);
                                else
                                    world->disable(ptr);
                            }
                            else if (enable)
                                ptr.getRefData().enable();
                            else
                                throw std::runtime_error("Objects in containers can't be disabled");
                        });
                        return 0;
                    }
                }
                throw std::runtime_error("Game object property is read-only");
            }>(lua, context, "__newindex");
        }

        template <class Obj>
        MWWorld::ContainerStore& inventoryStore(lua_State* lua)
        {
            const auto& inventory = *static_cast<const Inventory<Obj>*>(luaL_checkudata(lua, 1, inventoryType<Obj>()));
            const auto& ptr = inventory.mObj.ptr();
            return ptr.getClass().getContainerStore(ptr);
        }

        int inventoryMask(lua_State* lua)
        {
            using Store = MWWorld::ContainerStore;
            if (lua_isnoneornil(lua, 2))
                return Store::Type_All;
            lua_pushvalue(lua, 2);
            lua_rawget(lua, lua_upvalueindex(1));
            const auto id = lua_type(lua, -1) == LUA_TNUMBER ? lua_tointeger(lua, -1) : 0;
            lua_pop(lua, 1);
            switch (id)
            {
                case ESM::REC_ALCH:
                    return Store::Type_Potion;
                case ESM::REC_ARMO:
                    return Store::Type_Armor;
                case ESM::REC_BOOK:
                    return Store::Type_Book;
                case ESM::REC_CLOT:
                    return Store::Type_Clothing;
                case ESM::REC_INGR:
                    return Store::Type_Ingredient;
                case ESM::REC_LIGH:
                    return Store::Type_Light;
                case ESM::REC_MISC:
                    return Store::Type_Miscellaneous;
                case ESM::REC_WEAP:
                    return Store::Type_Weapon;
                case ESM::REC_APPA:
                    return Store::Type_Apparatus;
                case ESM::REC_LOCK:
                    return Store::Type_Lockpick;
                case ESM::REC_PROB:
                    return Store::Type_Probe;
                case ESM::REC_REPA:
                    return Store::Type_Repair;
                default:
                    throw std::runtime_error("Incorrect type argument in inventory:getAll");
            }
        }

        template <class Obj>
        void registerInventory(lua_State* lua)
        {
            using namespace LuaUtil::Binding;
            using Value = Inventory<Obj>;
            if (luaL_newmetatable(lua, inventoryType<Obj>()))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& value = *static_cast<const Value*>(luaL_checkudata(state, 1, inventoryType<Obj>()));
                    pushString(state, "Inventory[" + value.mObj.toString() + "]");
                    return 1;
                }>(lua, "__tostring");
                lua_createtable(lua, 0, 6);
                pushPackageToTypeTable(lua);
                setFunction<+[](lua_State* state) -> int {
                    const int mask = inventoryMask(state);
                    auto& store = inventoryStore<Obj>(state);
                    auto list = std::make_shared<std::vector<ObjectId>>();
                    for (auto it = store.begin(mask); it.getType() != -1; ++it)
                    {
                        const MWWorld::Ptr& item = *it;
                        MWBase::Environment::get().getWorldModel()->registerPtr(item);
                        list->push_back(getId(item));
                    }
                    pushObjectList(state, ObjectList<Obj>{ std::move(list) });
                    return 1;
                }>(lua, "getAll", 1);
                setFunction<+[](lua_State* state) -> int {
                    const auto id = ESM::RefId::deserializeText(checkString(state, 2));
                    lua_pushinteger(state, inventoryStore<Obj>(state).count(id));
                    return 1;
                }>(lua, "countOf");
                if constexpr (std::is_same_v<Obj, GObject>)
                {
                    setFunction<+[](lua_State* state) -> int {
                        inventoryStore<Obj>(state).resolve();
                        return 0;
                    }>(lua, "resolve");
                }
                setFunction<+[](lua_State* state) -> int {
                    const auto& value = *static_cast<const Value*>(luaL_checkudata(state, 1, inventoryType<Obj>()));
                    const auto& ptr = value.mObj.ptr();
                    // Don't initialize the container just to check its resolution status.
                    lua_pushboolean(
                        state, ptr.getRefData().getCustomData() && ptr.getClass().getContainerStore(ptr).isResolved());
                    return 1;
                }>(lua, "isResolved");
                setFunction<+[](lua_State* state) -> int {
                    const auto id = ESM::RefId::deserializeText(checkString(state, 2));
                    for (const MWWorld::Ptr& item : inventoryStore<Obj>(state))
                    {
                        if (item.getCellRef().getRefId() == id)
                        {
                            MWBase::Environment::get().getWorldModel()->registerPtr(item);
                            return pushCachedObject(state, Obj(getId(item)));
                        }
                    }
                    lua_pushnil(state);
                    return 1;
                }>(lua, "find");
                setFunction<+[](lua_State* state) -> int {
                    const auto id = ESM::RefId::deserializeText(checkString(state, 2));
                    auto list = std::make_shared<std::vector<ObjectId>>();
                    for (const MWWorld::Ptr& item : inventoryStore<Obj>(state))
                    {
                        if (item.getCellRef().getRefId() == id)
                        {
                            MWBase::Environment::get().getWorldModel()->registerPtr(item);
                            list->push_back(getId(item));
                        }
                    }
                    pushObjectList(state, ObjectList<Obj>{ std::move(list) });
                    return 1;
                }>(lua, "findAll");
                lua_setfield(lua, -2, "__index");
            }
            lua_pop(lua, 1);
        }

        template <class ObjectT>
        void initObjectBindings(const char* type, const Context& context)
        {
            lua_State* lua = context.mLua->unsafeState();
            luaL_newmetatable(lua, type);
            setObjectBindings<ObjectT>(lua, context);
            lua_pop(lua, 1);
            registerInventory<ObjectT>(lua);
        }
    } // namespace

    template <class Obj>
    void pushObjectList(lua_State* lua, ObjectList<Obj> list)
    {
        using namespace LuaUtil::Binding;
        if (luaL_newmetatable(lua, listType<Obj>()))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& list = *static_cast<const ObjectList<Obj>*>(luaL_checkudata(state, 1, listType<Obj>()));
                pushString(state, std::format("{{{} objects}}", list.mIds->size()));
                return 1;
            }>(lua, "__tostring");
            setFunction<+[](lua_State* state) -> int {
                const auto& list = *static_cast<const ObjectList<Obj>*>(luaL_checkudata(state, 1, listType<Obj>()));
                lua_pushnumber(state, static_cast<lua_Number>(list.mIds->size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& list = *static_cast<const ObjectList<Obj>*>(luaL_checkudata(state, 1, listType<Obj>()));
                const auto index = collectionIndex(state, 2, list.mIds->size());
                if (!index)
                {
                    lua_pushnil(state);
                    return 1;
                }
                return pushCachedObject(state, Obj((*list.mIds)[*index]));
            }>(lua, "__index");
            setArrayIteration(lua);
        }
        lua_pop(lua, 1);
        pushUserdata(lua, listType<Obj>(), std::move(list));
    }

    template <class Obj>
    const ObjectList<Obj>* readObjectList(lua_State* lua, int index)
    {
        return static_cast<const ObjectList<Obj>*>(testUserdata(lua, index, listType<Obj>()));
    }

    template <class Obj>
    void pushInventory(lua_State* lua, Inventory<Obj> inventory)
    {
        LuaUtil::Binding::pushUserdata(lua, inventoryType<Obj>(), std::move(inventory));
    }

    template void pushObjectList(lua_State*, LObjectList);
    template void pushObjectList(lua_State*, GObjectList);
    template const LObjectList* readObjectList<LObject>(lua_State*, int);
    template const GObjectList* readObjectList<GObject>(lua_State*, int);
    template void pushInventory(lua_State*, Inventory<LObject>);
    template void pushInventory(lua_State*, Inventory<GObject>);

    void initObjectBindingsForLocalScripts(const Context& context)
    {
        initObjectBindings<LObject>(localObjectType, context);
    }

    void initObjectBindingsForGlobalScripts(const Context& context)
    {
        initObjectBindings<GObject>(globalObjectType, context);
    }

    int indexLocalObject(lua_State* lua)
    {
        luaL_getmetatable(lua, localObjectType);
        lua_getfield(lua, -1, "__index");
        lua_remove(lua, -2);
        lua_pushvalue(lua, 1);
        lua_pushvalue(lua, 2);
        LuaUtil::Binding::call(lua, 2, 1);
        return 1;
    }

}
