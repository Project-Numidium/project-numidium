#include "worldbindings.hpp"
#include "collectionbindings.hpp"
#include "nativefunction.hpp"

#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/lua/luastate.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/statemanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/action.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/manualref.hpp"
#include "../mwworld/store.hpp"
#include "../mwworld/worldmodel.hpp"

#include "luamanagerimp.hpp"

#include "animationbindings.hpp"
#include "context.hpp"
#include "corebindings.hpp"
#include "mwscriptbindings.hpp"
#include "recordstore.hpp"

namespace MWLua
{

    static void checkGameInitialized(LuaUtil::LuaState* lua)
    {
        if (MWBase::Environment::get().getStateManager()->getState() == MWBase::StateManager::State_NoGame)
            throw std::runtime_error(
                "This function cannot be used until the game is fully initialized.\n" + lua->debugTraceback());
    }

    template <class T>
    bool tryCreateRecord(lua_State* lua, LuaUtil::LuaState* owner)
    {
        const T* record = readNativeRecord<T>(lua, 1);
        if (!record)
            return false;
        checkGameInitialized(owner);
        auto& store = *MWBase::Environment::get().getESMStore();
        if constexpr (std::is_same_v<T, ESM::NPC>)
        {
            if (!record->mId.empty())
            {
                auto copy = *record;
                copy.mId = {};
                pushRecord(lua, store.insert(copy));
                return true;
            }
        }
        pushRecord(lua, store.insert(*record));
        return true;
    }

    template <class... T>
    bool createRecordFromLua(lua_State* lua, LuaUtil::LuaState* owner)
    {
        return (tryCreateRecord<T>(lua, owner) || ...);
    }

    static void addWorldTimeBindings(lua_State* lua, const Context& context)
    {
        using Misc::FiniteFloat;

        Misc::NotNullPtr<MWBase::World> world = MWBase::Environment::get().getWorld();
        MWWorld::DateTimeManager* timeManager = world->getTimeManager();

        Native::bind(lua, "advanceTime", [context, world](const FiniteFloat hours) {
            if (hours <= 0.0f)
                throw std::runtime_error("Time may only be advanced forward");

            context.mLuaManager->addAction([world, hours] {
                world->advanceTime(hours);
                MWBase::Environment::get().getMechanicsManager()->fastForwardAi();
            });
        });

        Native::bind(
            lua, "setGameTimeScale", [timeManager](const FiniteFloat scale) { timeManager->setGameTimeScale(scale); });
        Native::bind(lua, "setSimulationTimeScale", [context, timeManager](const FiniteFloat scale) {
            context.mLuaManager->addAction([scale, timeManager] { timeManager->setSimulationTimeScale(scale); });
        });

        Native::bind(lua, "pause",
            [timeManager](std::optional<std::string_view> tag) { timeManager->pause(tag.value_or("paused")); });
        Native::bind(lua, "unpause",
            [timeManager](std::optional<std::string_view> tag) { timeManager->unpause(tag.value_or("paused")); });
        lua_pushlightuserdata(lua, timeManager);
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto& time = *static_cast<MWWorld::DateTimeManager*>(lua_touserdata(state, lua_upvalueindex(1)));
            lua_newtable(state);
            for (const auto& tag : time.getPausedTags())
            {
                LuaUtil::Binding::pushString(state, tag);
                lua_pushvalue(state, -1);
                lua_rawset(state, -3);
            }
            return 1;
        }>(lua, "getPausedTags", 1);
    }

    static void addCellGetters(lua_State* lua)
    {
        Native::bind(lua, "getCellByName", [](std::string_view name) {
            return GCell{ &MWBase::Environment::get().getWorldModel()->getCell(name, /*forceLoad=*/false) };
        });
        Native::bind(lua, "getCellById", [](std::string_view stringId) {
            return GCell{ &MWBase::Environment::get().getWorldModel()->getCell(
                ESM::RefId::deserializeText(stringId), /*forceLoad=*/false) };
        });
        Native::bind(lua, "getExteriorCell", [](int x, int y, Native::Value cellOrName) {
            ESM::RefId worldspace;
            if (const auto* cell = readGlobalCell(cellOrName.lua, cellOrName.index))
                worldspace = cell->mStore->getCell()->getWorldSpace();
            else if (lua_type(cellOrName.lua, cellOrName.index) == LUA_TSTRING
                && !cellOrName.as<std::string_view>().empty())
                worldspace = MWBase::Environment::get()
                                 .getWorldModel()
                                 ->getCell(cellOrName.as<std::string_view>())
                                 .getCell()
                                 ->getWorldSpace();
            else
                worldspace = ESM::Cell::sDefaultWorldspaceId;
            return GCell{ &MWBase::Environment::get().getWorldModel()->getExterior(
                ESM::ExteriorCellLocation(x, y, worldspace), /*forceLoad=*/false) };
        });

        using namespace LuaUtil::Binding;
        constexpr char cellsType[] = "Numidium.World.Cells";
        if (luaL_newmetatable(lua, cellsType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& store = *MWBase::Environment::get().getESMStore();
                lua_pushnumber(state,
                    static_cast<lua_Number>(store.get<ESM::Cell>().getSize() + store.get<ESM4::Cell>().getSize()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& store = *MWBase::Environment::get().getESMStore();
                const auto& oldCells = store.get<ESM::Cell>();
                const auto& newCells = store.get<ESM4::Cell>();
                const auto index = collectionIndex(state, 2, oldCells.getSize() + newCells.getSize());
                if (!index)
                {
                    lua_pushnil(state);
                    return 1;
                }
                ESM::RefId id = *index < oldCells.getSize() ? oldCells.at(*index)->mId
                                                            : newCells.at(*index - oldCells.getSize())->mId;
                return pushCachedObject(
                    state, GCell{ &MWBase::Environment::get().getWorldModel()->getCell(id, /*forceLoad=*/false) });
            }>(lua, "__index");
            setArrayIteration(lua);
        }
        lua_pop(lua, 1);
        pushUserdata(lua, cellsType, false);
        lua_setfield(lua, -2, "cells");
    }

    void pushWorldPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);

        addCoreTimeBindings(lua, context);
        addWorldTimeBindings(lua, context);
        addCellGetters(lua);
        pushMWScriptBindings(context);
        lua_setfield(lua, -2, "mwscript");

        pushObjectList(lua, GObjectList{ context.mObjectLists->getActorsInScene() });
        lua_setfield(lua, -2, "activeActors");
        pushObjectList(lua, GObjectList{ context.mObjectLists->getPlayers() });
        lua_setfield(lua, -2, "players");

        Native::bind(lua, "getObjectsInRange", [](const glm::vec3& position, Misc::FiniteFloat range) -> GObjectList {
            std::vector<MWWorld::Ptr> objects;
            MWBase::Environment::get().getMechanicsManager()->getObjectsInRange(
                Misc::Convert::fromGlm(position), range, objects);
            GObjectList objList;
            objList.mIds = std::make_shared<std::vector<ObjectId>>();
            objList.mIds->reserve(objects.size());
            for (const auto& object : objects)
                objList.mIds->push_back(getId(object));
            return objList;
        });
        Native::bind(
            lua, "createObject", [lua = context.mLua](std::string_view recordId, std::optional<int> count) -> GObject {
                checkGameInitialized(lua);
                MWWorld::ManualRef mref(
                    *MWBase::Environment::get().getESMStore(), ESM::RefId::deserializeText(recordId));
                const MWWorld::Ptr& ptr = mref.getPtr();
                ptr.getRefData().disable();
                MWWorld::CellStore& cell = MWBase::Environment::get().getWorldModel()->getDraftCell();
                MWWorld::Ptr newPtr = ptr.getClass().copyToCell(ptr, cell, count.value_or(1));
                return GObject(newPtr);
            });
        Native::bind(lua, "getObjectByFormId", [](std::string_view formIdStr) -> GObject {
            ESM::RefId refId = ESM::RefId::deserializeText(formIdStr);
            if (!refId.is<ESM::FormId>())
                throw std::runtime_error("FormId expected, got " + std::string(formIdStr) + "; use core.getFormId");
            return GObject(*refId.getIf<ESM::FormId>());
        });
        LuaUtil::Binding::setFunction<+[](lua_State* state) -> int {
            const auto id = ESM::RefId::deserializeText(LuaUtil::Binding::checkString(state, 1));
            const auto worldSpace = Native::read<std::optional<std::string_view>>(state, 2);
            const bool searchUnloaded = !Native::read<std::optional<bool>>(state, 3).value_or(false);
            lua_newtable(state);
            if (id.empty())
                return 1;
            ESM::RefId worldSpaceId;
            if (worldSpace)
            {
                worldSpaceId = ESM::RefId::deserializeText(*worldSpace);
                if (worldSpaceId.empty())
                    return 1;
            }
            const auto ptrs = MWBase::Environment::get().getWorldModel()->getAll(id, worldSpaceId, searchUnloaded);
            int index = 1;
            for (const auto& ptr : ptrs)
            {
                pushCachedObject(state, GObject(ptr));
                lua_rawseti(state, -2, index++);
            }
            return 1;
        }>(lua, "getObjectsByRecordId");

        lua_State* state = lua;
        lua_pushlightuserdata(state, context.mLua);
        LuaUtil::Binding::pushFunction<+[](lua_State* lua) -> int {
            auto* owner = static_cast<LuaUtil::LuaState*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (!createRecordFromLua<ESM::Activator, ESM::Armor, ESM::Clothing, ESM::CreatureLevList, ESM::Book,
                    ESM::Enchantment, ESM::Ingredient, ESM::ItemLevList, ESM::Miscellaneous, ESM::Potion, ESM::Probe,
                    ESM::Spell, ESM::Static, ESM::NPC, ESM::Creature, ESM::Container, ESM::Door, ESM::Weapon,
                    ESM::Light>(lua, owner))
                throw std::runtime_error("Expected a supported record draft");
            return 1;
        }>(state, 1);
        lua_setfield(state, -2, "createRecord");

        Native::bind(lua, "_runStandardActivationAction", [context](const GObject& object, const GObject& actor) {
            if (!object.ptr().getRefData().activate())
                return;
            context.mLuaManager->addAction(
                [object, actor] {
                    const MWWorld::Ptr& objPtr = object.ptr();
                    const MWWorld::Ptr& actorPtr = actor.ptr();
                    objPtr.getClass().activate(objPtr, actorPtr)->execute(actorPtr);
                },
                "_runStandardActivationAction");
        });
        Native::bind(lua, "_runStandardUseAction", [context](const GObject& object, const GObject& actor, bool force) {
            context.mLuaManager->addAction(
                [object, actor, force] {
                    const MWWorld::Ptr& actorPtr = actor.ptr();
                    const MWWorld::Ptr& objectPtr = object.ptr();
                    if (actorPtr == MWBase::Environment::get().getWorld()->getPlayerPtr())
                        MWBase::Environment::get().getWindowManager()->useItem(objectPtr, force);
                    else
                    {
                        std::unique_ptr<MWWorld::Action> action = objectPtr.getClass().use(objectPtr, force);
                        action->execute(actorPtr, true);
                    }
                },
                "_runStandardUseAction");
        });

        pushWorldVfxBindings(context);
        lua_setfield(lua, -2, "vfx");

        LuaUtil::wrapReadOnly(lua);
    }
}
