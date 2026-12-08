#include "cellbindings.hpp"

#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/loadweap.hpp>

#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadalch.hpp>
#include <components/esm4/loadammo.hpp>
#include <components/esm4/loadarmo.hpp>
#include <components/esm4/loadbook.hpp>
#include <components/esm4/loadclot.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadflor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadimod.hpp>
#include <components/esm4/loadingr.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esm4/loadmisc.hpp>
#include <components/esm4/loadmstt.hpp>
#include <components/esm4/loadscol.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/esm4/loadweap.hpp>

#include <components/lua/sharedvalues.hpp>
#include <components/misc/convert.hpp>

#include <components/translation/translation.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/worldmodel.hpp"

#include "collectionbindings.hpp"
#include "object.hpp"
#include "types/types.hpp"

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        constexpr char pathGridType[] = "ESM3_PathGrid";

        int getAll(lua_State* lua)
        {
            const auto& cell = checkObjectOrCell<GCell>(lua, 1);
            if (cell.mStore->getState() != MWWorld::CellStore::State_Loaded)
                cell.mStore->load();
            ObjectIdList res = std::make_shared<std::vector<ObjectId>>();
            auto visitor = [&](const MWWorld::Ptr& ptr) {
                if (ptr.mRef->isDeleted())
                    return true;
                MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
                if (getLiveCellRefType(ptr.mRef) == ptr.getType())
                    res->push_back(getId(ptr));
                return true;
            };

            bool ok = true;
            if (lua_isnoneornil(lua, 2))
                cell.mStore->forEach(std::move(visitor));
            else
            {
                lua_pushvalue(lua, 2);
                lua_rawget(lua, lua_upvalueindex(1));
                const auto typeId = lua_type(lua, -1) == LUA_TNUMBER ? lua_tointeger(lua, -1) : 0;
                lua_pop(lua, 1);
                switch (typeId)
                {
                    case ESM::REC_INTERNAL_PLAYER:
                    {
                        MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
                        if (player.getCell() == cell.mStore)
                            res->push_back(getId(player));
                    }
                    break;

                    case ESM::REC_CREA:
                        cell.mStore->forEachType<ESM::Creature>(visitor);
                        break;
                    case ESM::REC_NPC_:
                        cell.mStore->forEachType<ESM::NPC>(visitor);
                        break;
                    case ESM::REC_ACTI:
                        cell.mStore->forEachType<ESM::Activator>(visitor);
                        break;
                    case ESM::REC_DOOR:
                        cell.mStore->forEachType<ESM::Door>(visitor);
                        break;
                    case ESM::REC_CONT:
                        cell.mStore->forEachType<ESM::Container>(visitor);
                        break;

                    case ESM::REC_ALCH:
                        cell.mStore->forEachType<ESM::Potion>(visitor);
                        break;
                    case ESM::REC_ARMO:
                        cell.mStore->forEachType<ESM::Armor>(visitor);
                        break;
                    case ESM::REC_BOOK:
                        cell.mStore->forEachType<ESM::Book>(visitor);
                        break;
                    case ESM::REC_CLOT:
                        cell.mStore->forEachType<ESM::Clothing>(visitor);
                        break;
                    case ESM::REC_INGR:
                        cell.mStore->forEachType<ESM::Ingredient>(visitor);
                        break;
                    case ESM::REC_LIGH:
                        cell.mStore->forEachType<ESM::Light>(visitor);
                        break;
                    case ESM::REC_MISC:
                        cell.mStore->forEachType<ESM::Miscellaneous>(visitor);
                        break;
                    case ESM::REC_WEAP:
                        cell.mStore->forEachType<ESM::Weapon>(visitor);
                        break;
                    case ESM::REC_APPA:
                        cell.mStore->forEachType<ESM::Apparatus>(visitor);
                        break;
                    case ESM::REC_LOCK:
                        cell.mStore->forEachType<ESM::Lockpick>(visitor);
                        break;
                    case ESM::REC_PROB:
                        cell.mStore->forEachType<ESM::Probe>(visitor);
                        break;
                    case ESM::REC_REPA:
                        cell.mStore->forEachType<ESM::Repair>(visitor);
                        break;
                    case ESM::REC_STAT:
                        cell.mStore->forEachType<ESM::Static>(visitor);
                        break;
                    case ESM::REC_LEVC:
                        cell.mStore->forEachType<ESM::CreatureLevList>(visitor);
                        break;

                    case ESM::REC_ACTI4:
                        cell.mStore->forEachType<ESM4::Activator>(visitor);
                        break;
                    case ESM::REC_AMMO4:
                        cell.mStore->forEachType<ESM4::Ammunition>(visitor);
                        break;
                    case ESM::REC_ARMO4:
                        cell.mStore->forEachType<ESM4::Armor>(visitor);
                        break;
                    case ESM::REC_BOOK4:
                        cell.mStore->forEachType<ESM4::Book>(visitor);
                        break;
                    case ESM::REC_CLOT4:
                        cell.mStore->forEachType<ESM4::Clothing>(visitor);
                        break;
                    case ESM::REC_CONT4:
                        cell.mStore->forEachType<ESM4::Container>(visitor);
                        break;
                    case ESM::REC_DOOR4:
                        cell.mStore->forEachType<ESM4::Door>(visitor);
                        break;
                    case ESM::REC_FLOR4:
                        cell.mStore->forEachType<ESM4::Flora>(visitor);
                        break;
                    case ESM::REC_FURN4:
                        cell.mStore->forEachType<ESM4::Furniture>(visitor);
                        break;
                    case ESM::REC_IMOD4:
                        cell.mStore->forEachType<ESM4::ItemMod>(visitor);
                        break;
                    case ESM::REC_INGR4:
                        cell.mStore->forEachType<ESM4::Ingredient>(visitor);
                        break;
                    case ESM::REC_LIGH4:
                        cell.mStore->forEachType<ESM4::Light>(visitor);
                        break;
                    case ESM::REC_MISC4:
                        cell.mStore->forEachType<ESM4::MiscItem>(visitor);
                        break;
                    case ESM::REC_MSTT4:
                        cell.mStore->forEachType<ESM4::MovableStatic>(visitor);
                        break;
                    case ESM::REC_ALCH4:
                        cell.mStore->forEachType<ESM4::Potion>(visitor);
                        break;
                    case ESM::REC_SCOL4:
                        cell.mStore->forEachType<ESM4::StaticCollection>(visitor);
                        break;
                    case ESM::REC_STAT4:
                        cell.mStore->forEachType<ESM4::Static>(visitor);
                        break;
                    case ESM::REC_TREE4:
                        cell.mStore->forEachType<ESM4::Tree>(visitor);
                        break;
                    case ESM::REC_WEAP4:
                        cell.mStore->forEachType<ESM4::Weapon>(visitor);
                        break;

                    default:
                        ok = false;
                }
            }
            if (!ok)
                throw std::runtime_error("Incorrect type argument in cell:getAll");
            pushObjectList(lua, GObjectList{ std::move(res) });
            return 1;
        }

        const ESM::Pathgrid& getPathGrid(lua_State* lua)
        {
            return **static_cast<const ESM::Pathgrid**>(luaL_checkudata(lua, 1, pathGridType));
        }

        void pushPathGrid(lua_State* lua, const ESM::Pathgrid* pathgrid)
        {
            if (!pathgrid || pathgrid->mPoints.empty())
            {
                lua_pushnil(lua);
                return;
            }
            if (luaL_newmetatable(lua, pathGridType))
            {
                setFunction<+[](lua_State* state) -> int {
                    pushString(state, "ESM3_PathGrid[" + getPathGrid(state).mCell.toDebugString() + "]");
                    return 1;
                }>(lua, "__tostring");
                lua_createtable(lua, 0, 1);
                setFunction<+[](lua_State* state) -> int {
                    const auto& grid = getPathGrid(state);
                    lua_createtable(state, static_cast<int>(grid.mPoints.size()), 0);
                    const int points = lua_gettop(state);
                    int i = 1;
                    for (const auto& point : grid.mPoints)
                    {
                        lua_createtable(state, 0, 3);
                        lua_pushboolean(state, point.mAutogenerated == 0);
                        lua_setfield(state, -2, "autoGenerated");
                        LuaUtil::pushMathValue(state, Misc::Convert::toGlm(Misc::Convert::makeOsgVec3f(point)));
                        lua_setfield(state, -2, "relativePosition");
                        lua_newtable(state);
                        lua_setfield(state, -2, "connections");
                        lua_rawseti(state, points, i++);
                    }
                    const auto connect = [&](std::size_t from, std::size_t to) {
                        if (from >= grid.mPoints.size() || to >= grid.mPoints.size())
                            throw std::runtime_error("Invalid path grid edge");
                        lua_rawgeti(state, points, static_cast<int>(from + 1));
                        lua_getfield(state, -1, "connections");
                        lua_rawgeti(state, points, static_cast<int>(to + 1));
                        lua_rawseti(state, -2, static_cast<int>(lua_objlen(state, -2)) + 1);
                        lua_pop(state, 2);
                    };
                    for (const auto& edge : grid.mEdges)
                    {
                        connect(edge.mV0, edge.mV1);
                        connect(edge.mV1, edge.mV0);
                    }
                    return 1;
                }>(lua, "getPoints");
                lua_setfield(lua, -2, "__index");
            }
            lua_pop(lua, 1);
            pushUserdata(lua, pathGridType, pathgrid);
        }

        template <class CellT, class ObjectT>
        void initCellBindings(const Context& context, const char* type)
        {
            lua_State* lua = context.mLua->unsafeState();
            luaL_newmetatable(lua, type);
            setFunction<+[](lua_State* state) -> int {
                const auto& lhs = checkObjectOrCell<CellT>(state, 1);
                const auto* rhs = readObjectOrCell<CellT>(state, 2);
                lua_pushboolean(state, rhs && lhs.mStore == rhs->mStore);
                return 1;
            }>(lua, "__eq");
            setFunction<+[](lua_State* state) -> int {
                const auto* cell = checkObjectOrCell<CellT>(state, 1).mStore->getCell();
                if (cell->isExterior())
                    pushString(state,
                        std::format("exterior({}, {}, {})", cell->getGridX(), cell->getGridY(),
                            cell->getWorldSpace().toDebugString()));
                else
                    pushString(state, std::format("interior({})", cell->getNameId()));
                return 1;
            }>(lua, "__tostring");
            lua_createtable(lua, 0, 3);
            setFunction<+[](lua_State* state) -> int {
                const auto* cell = checkObjectOrCell<CellT>(state, 1).mStore->getCell();
                const auto tag = checkString(state, 2);
                lua_pushboolean(state,
                    (tag == "NoSleep" && cell->noSleep()) || (tag == "QuasiExterior" && cell->isQuasiExterior()));
                return 1;
            }>(lua, "hasTag");
            setFunction<+[](lua_State* state) -> int {
                const auto* cell = checkObjectOrCell<CellT>(state, 1).mStore;
                const auto& ptr = checkObjectOrCell<ObjectT>(state, 2).ptr();
                lua_pushboolean(state,
                    ptr.isInCell()
                        && (ptr.getCell() == cell
                            || ptr.getCell()->getCell()->getWorldSpace() == cell->getCell()->getWorldSpace()));
                return 1;
            }>(lua, "isInSameSpace");
            if constexpr (std::is_same_v<CellT, GCell>)
            {
                pushPackageToTypeTable(lua);
                setFunction<getAll>(lua, "getAll", 1);
            }
            setFunction<+[](lua_State* state) -> int {
                const auto* store = checkObjectOrCell<CellT>(state, 1).mStore;
                const auto* cell = store->getCell();
                const auto key = checkString(state, 2);
                if (key == "name")
                    pushString(state, cell->getNameId());
                else if (key == "displayName")
                {
                    const auto& translations
                        = MWBase::Environment::get().getWindowManager()->getTranslationDataStorage();
                    pushString(state, translations.translateCellName(cell->getNameId()));
                }
                else if (key == "id")
                    LuaUtil::pushRefId(state, cell->getId());
                else if (key == "region")
                    LuaUtil::pushRefId(state, cell->getRegion());
                else if (key == "worldSpaceId")
                    LuaUtil::pushRefId(state, cell->getWorldSpace());
                else if (key == "gridX")
                    lua_pushinteger(state, cell->getGridX());
                else if (key == "gridY")
                    lua_pushinteger(state, cell->getGridY());
                else if (key == "hasWater")
                    lua_pushboolean(state, cell->hasWater());
                else if (key == "hasSky")
                    lua_pushboolean(state, cell->isExterior() || cell->isQuasiExterior());
                else if (key == "isExterior")
                    lua_pushboolean(state, store->isExterior());
                else if (key == "hasBeenLoaded")
                    lua_pushboolean(state, store->getState() == MWWorld::CellStore::State_Loaded);
                else if (key == "isQuasiExterior")
                    lua_pushboolean(state, cell->isQuasiExterior());
                else if (key == "waterLevel")
                {
                    if (cell->hasWater())
                        lua_pushnumber(state, store->getWaterLevel());
                    else
                        lua_pushnil(state);
                }
                else if (key == "pathGrid")
                    pushPathGrid(state, MWBase::Environment::get().getESMStore()->get<ESM::Pathgrid>().search(*cell));
                else
                {
                    lua_pushvalue(state, 2);
                    lua_rawget(state, lua_upvalueindex(1));
                }
                return 1;
            }>(lua, "__index", 1);
            lua_pop(lua, 1);
        }
    }

    void initCellBindingsForLocalScripts(const Context& context)
    {
        initCellBindings<LCell, LObject>(context, localCellType);
    }

    void initCellBindingsForGlobalScripts(const Context& context)
    {
        initCellBindings<GCell, GObject>(context, globalCellType);
    }
}
