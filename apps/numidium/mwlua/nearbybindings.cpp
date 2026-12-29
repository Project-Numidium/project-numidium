#include "nearbybindings.hpp"
#include <components/misc/vector.hpp>

#include <components/detournavigator/navigator.hpp>
#include <components/detournavigator/navigatorutils.hpp>
#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/constants.hpp>
#include <components/misc/convert.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwworld/cell.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/scene.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"
#include "objectlists.hpp"

#include <optional>
#include <vector>

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        constexpr char rayResultType[] = "Numidium.RaycastResult";
        constexpr auto defaultFlags = DetourNavigator::Flag_walk | DetourNavigator::Flag_swim
            | DetourNavigator::Flag_openDoor | DetourNavigator::Flag_usePathgrid;

        MWBase::World& world()
        {
            return *MWBase::Environment::get().getWorld();
        }

        LuaManager& manager(lua_State* lua)
        {
            return *static_cast<LuaManager*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        Misc::Vec3f readVector(lua_State* lua, int index)
        {
            if (auto value = LuaUtil::readMathValue<glm::vec3>(lua, index))
                return Misc::Convert::fromGlm(*value);
            throw std::runtime_error("Expected a vector3");
        }

        void pushVector(lua_State* lua, const std::optional<Misc::Vec3f>& value)
        {
            if (value)
                LuaUtil::pushMathValue(lua, Misc::Convert::toGlm(*value));
            else
                lua_pushnil(lua);
        }

        class Options
        {
        public:
            Options(lua_State* lua, int index)
                : mLua(lua)
                , mIndex(absoluteIndex(lua, index))
            {
                if (!lua_isnoneornil(lua, index) && !lua_istable(lua, index))
                    throw std::runtime_error("Expected an options table");
                if (lua_isnoneornil(lua, index))
                    mIndex = 0;
            }

            void withField(const char* key, auto read) const
            {
                if (mIndex == 0)
                    return;
                StackGuard stack(mLua);
                lua_getfield(mLua, mIndex, key);
                if (!lua_isnil(mLua, -1))
                    read(mLua, lua_gettop(mLua));
            }

            template <class T>
            T number(const char* key, T fallback) const
            {
                withField(key, [&](lua_State* lua, int index) {
                    if constexpr (std::is_integral_v<T>)
                        fallback = checkInteger<T>(lua, index);
                    else
                        fallback = static_cast<T>(checkNumber(lua, index));
                });
                return fallback;
            }

        private:
            lua_State* mLua;
            int mIndex;
        };

        template <class T>
        std::vector<T> parseIgnoreList(const Options& options)
        {
            std::vector<T> ignore;
            options.withField("ignore", [&](lua_State* lua, int index) {
                if (const auto* object = readObjectOrCell<LObject>(lua, index))
                    ignore.emplace_back(object->ptr());
                else if (const auto* list = readObjectList<LObject>(lua, index))
                {
                    for (const auto& id : *list->mIds)
                        ignore.emplace_back(LObject(id).ptr());
                }
                else
                {
                    if (!lua_istable(lua, index))
                        throw std::runtime_error("Expected a GameObject, object list, or table for ignore");
                    lua_pushnil(lua);
                    while (lua_next(lua, index))
                    {
                        const auto* entry = readObjectOrCell<LObject>(lua, -1);
                        if (!entry)
                            throw std::runtime_error("Table value is not a GameObject");
                        ignore.emplace_back(entry->ptr());
                        lua_pop(lua, 1);
                    }
                }
            });
            return ignore;
        }

        DetourNavigator::AgentBounds readBounds(const Options& options)
        {
            DetourNavigator::AgentBounds bounds{ Settings::game().mActorCollisionShapeType,
                Misc::Convert::fromGlm(Settings::game().mDefaultActorPathfindHalfExtents.get()) };
            options.withField("agentBounds", [&](lua_State* lua, int index) {
                const Options values(lua, index);
                bounds.mShapeType = static_cast<DetourNavigator::CollisionShapeType>(
                    values.number("shapeType", static_cast<int>(bounds.mShapeType)));
                values.withField("halfExtents",
                    [&](lua_State* state, int value) { bounds.mHalfExtents = readVector(state, value); });
            });
            return bounds;
        }

        DetourNavigator::Flags readFlags(const Options& options)
        {
            return options.number("includeFlags", static_cast<DetourNavigator::Flags>(defaultFlags));
        }

        int castRay(lua_State* lua)
        {
            const auto from = readVector(lua, 1);
            const auto to = readVector(lua, 2);
            const Options options(lua, 3);
            const auto ignore = parseIgnoreList<MWWorld::ConstPtr>(options);
            const auto mask = options.number("collisionType", static_cast<int>(MWPhysics::CollisionType_Default));
            const auto radius = options.number("radius", 0.f);
            const auto& rayCasting = *world().getRayCasting();
            if (radius <= 0)
                pushRayResult(lua, rayCasting.castRay(from, to, ignore, {}, mask));
            else
            {
                for (const auto& ptr : ignore)
                    if (!ptr.isEmpty())
                        throw std::logic_error("Currently castRay doesn't support `ignore` when radius > 0");
                pushRayResult(lua, rayCasting.castSphere(from, to, radius, mask));
            }
            return 1;
        }

        MWPhysics::RayCastingResult renderingRay(
            const Misc::Vec3f& from, const Misc::Vec3f& to, const std::vector<MWWorld::Ptr>& ignore)
        {
            MWPhysics::RayCastingResult result;
            world().castRenderingRay(result, from, to, false, false, false, ignore);
            return result;
        }

        int castRenderingRay(lua_State* lua)
        {
            const auto from = readVector(lua, 1);
            const auto to = readVector(lua, 2);
            if (!manager(lua).isProcessingInputEvents())
                throw std::logic_error(
                    "castRenderingRay can be used only in player scripts during processing of input events; "
                    "use asyncCastRenderingRay instead.");
            pushRayResult(lua, renderingRay(from, to, parseIgnoreList<MWWorld::Ptr>(Options(lua, 3))));
            return 1;
        }

        int asyncCastRenderingRay(lua_State* lua)
        {
            const auto from = readVector(lua, 2);
            const auto to = readVector(lua, 3);
            auto ignore = parseIgnoreList<MWWorld::Ptr>(Options(lua, 4));
            auto callback = LuaUtil::Callback::fromLua(lua, 1);
            auto& luaManager = manager(lua);
            luaManager.addAction([&luaManager, callback = std::move(callback), ignore = std::move(ignore), from, to] {
                const auto result = renderingRay(from, to, ignore);
                luaManager.queueCallback(callback, [&](lua_State* state) { pushRayResult(state, result); });
            });
            return 0;
        }

        int findPath(lua_State* lua)
        {
            const auto source = readVector(lua, 1);
            const auto destination = readVector(lua, 2);
            const Options options(lua, 3);
            DetourNavigator::AreaCosts areaCosts{};
            options.withField("areaCosts", [&](lua_State* state, int index) {
                const Options costs(state, index);
                areaCosts.mWater = costs.number("water", areaCosts.mWater);
                areaCosts.mDoor = costs.number("door", areaCosts.mDoor);
                areaCosts.mPathgrid = costs.number("pathgrid", areaCosts.mPathgrid);
                areaCosts.mGround = costs.number("ground", areaCosts.mGround);
            });
            std::vector<Misc::Vec3f> checkpoints;
            options.withField("checkpoints", [&](lua_State* state, int index) {
                if (!lua_istable(state, index))
                    throw std::runtime_error("Expected a checkpoints table");
                lua_pushnil(state);
                while (lua_next(state, index))
                {
                    if (checkInteger<size_t>(state, -2) != checkpoints.size() + 1)
                        throw std::runtime_error("checkpoints is not an array");
                    checkpoints.push_back(readVector(state, -1));
                    lua_pop(state, 1);
                }
            });
            std::vector<Misc::Vec3f> path;
            const auto status = DetourNavigator::findPath(*world().getNavigator(), readBounds(options), source,
                destination, readFlags(options), areaCosts, options.number("destinationTolerance", 1.f), checkpoints,
                std::back_inserter(path));
            lua_pushinteger(lua, static_cast<int>(status));
            lua_createtable(lua, static_cast<int>(path.size()), 0);
            int index = 1;
            for (const auto& value : path)
            {
                LuaUtil::pushMathValue(lua, Misc::Convert::toGlm(value));
                lua_rawseti(lua, -2, index++);
            }
            return 2;
        }

        int findRandomPoint(lua_State* lua)
        {
            const auto position = readVector(lua, 1);
            const auto radius = static_cast<float>(checkNumber(lua, 2));
            const Options options(lua, 3);
            constexpr auto random = [] { return Misc::Rng::rollProbability(world().getPrng()); };
            pushVector(lua,
                DetourNavigator::findRandomPointAroundCircle(
                    *world().getNavigator(), readBounds(options), position, radius, readFlags(options), random));
            return 1;
        }

        int castNavigationRay(lua_State* lua)
        {
            const auto from = readVector(lua, 1);
            const auto to = readVector(lua, 2);
            const Options options(lua, 3);
            pushVector(lua,
                DetourNavigator::raycast(*world().getNavigator(), readBounds(options), from, to, readFlags(options)));
            return 1;
        }

        int findNearestNavMeshPosition(lua_State* lua)
        {
            const auto position = readVector(lua, 1);
            const Options options(lua, 2);
            std::optional<Misc::Vec3f> searchArea;
            options.withField(
                "searchAreaHalfExtents", [&](lua_State* state, int index) { searchArea = readVector(state, index); });
            if (!searchArea)
            {
                const bool esm4 = MWBase::Environment::get().getWorldScene()->getCurrentCell()->getCell()->isEsm4();
                const auto extent
                    = static_cast<float>(esm4 ? (1 + 2 * Constants::ESM4CellGridRadius) * Constants::ESM4CellSizeInUnits
                                              : (1 + 2 * Constants::CellGridRadius) * Constants::CellSizeInUnits);
                searchArea.emplace(extent, extent, extent);
            }
            pushVector(lua,
                DetourNavigator::findNearestNavMeshPosition(
                    *world().getNavigator(), readBounds(options), position, *searchArea, readFlags(options)));
            return 1;
        }

        void pushConstants(lua_State* lua, const char* name, std::initializer_list<std::pair<const char*, int>> values)
        {
            lua_createtable(lua, 0, static_cast<int>(values.size()));
            for (const auto& [key, value] : values)
            {
                lua_pushinteger(lua, value);
                lua_setfield(lua, -2, key);
            }
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, name);
        }
    }

    void pushRayResult(lua_State* lua, const MWPhysics::RayCastingResult& value)
    {
        using Result = MWPhysics::RayCastingResult;
        if (luaL_newmetatable(lua, rayResultType))
        {
            setFunction<+[](lua_State* state) -> int {
                const auto& result = *static_cast<const Result*>(luaL_checkudata(state, 1, rayResultType));
                if (lua_type(state, 2) == LUA_TSTRING)
                {
                    const auto key = checkString(state, 2);
                    if (key == "hit")
                    {
                        lua_pushboolean(state, result.mHit);
                        return 1;
                    }
                    if (result.mHit && (key == "hitPos" || key == "hitNormal"))
                    {
                        LuaUtil::pushMathValue(
                            state, Misc::Convert::toGlm(key == "hitPos" ? result.mHitPos : result.mHitNormal));
                        return 1;
                    }
                    if (key == "hitObject" && !result.mHitObject.isEmpty())
                        return pushCachedObject(state, LObject(getId(result.mHitObject)));
                }
                lua_pushnil(state);
                return 1;
            }>(lua, "__index");
        }
        lua_pop(lua, 1);
        pushUserdata(lua, rayResultType, value);
    }

    void pushNearbyPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        lua_newtable(lua);
        setFunction<castRay>(lua, "castRay");
        lua_pushlightuserdata(lua, context.mLuaManager);
        setFunction<castRenderingRay>(lua, "castRenderingRay", 1);
        lua_pushlightuserdata(lua, context.mLuaManager);
        setFunction<asyncCastRenderingRay>(lua, "asyncCastRenderingRay", 1);
        setFunction<+[](lua_State* state) -> int {
            const auto text = checkString(state, 1);
            const auto id = ESM::RefId::deserializeText(text);
            if (!id.is<ESM::FormId>())
                throw std::runtime_error("FormId expected, got " + std::string(text) + "; use core.getFormId");
            return pushCachedObject(state, LObject(*id.getIf<ESM::FormId>()));
        }>(lua, "getObjectByFormId");
        setFunction<findPath>(lua, "findPath");
        setFunction<findRandomPoint>(lua, "findRandomPointAroundCircle");
        setFunction<castNavigationRay>(lua, "castNavigationRay");
        setFunction<findNearestNavMeshPosition>(lua, "findNearestNavMeshPosition");

        auto& lists = *context.mObjectLists;
        const auto setList = [lua](const char* name, auto ids) {
            pushObjectList(lua, LObjectList{ std::move(ids) });
            lua_setfield(lua, -2, name);
        };
        setList("activators", lists.getActivatorsInScene());
        setList("actors", lists.getActorsInScene());
        setList("containers", lists.getContainersInScene());
        setList("doors", lists.getDoorsInScene());
        setList("items", lists.getItemsInScene());
        setList("players", lists.getPlayers());

        pushConstants(lua, "COLLISION_TYPE",
            {
                { "World", static_cast<int>(MWPhysics::CollisionType_World) },
                { "Door", static_cast<int>(MWPhysics::CollisionType_Door) },
                { "Actor", static_cast<int>(MWPhysics::CollisionType_Actor) },
                { "HeightMap", static_cast<int>(MWPhysics::CollisionType_HeightMap) },
                { "Projectile", static_cast<int>(MWPhysics::CollisionType_Projectile) },
                { "Water", static_cast<int>(MWPhysics::CollisionType_Water) },
                { "Default", static_cast<int>(MWPhysics::CollisionType_Default) },
                { "AnyPhysical", static_cast<int>(MWPhysics::CollisionType_AnyPhysical) },
                { "Camera", static_cast<int>(MWPhysics::CollisionType_CameraOnly) },
                { "VisualOnly", static_cast<int>(MWPhysics::CollisionType_VisualOnly) },
            });
        pushConstants(lua, "NAVIGATOR_FLAGS",
            {
                { "Walk", static_cast<int>(DetourNavigator::Flag_walk) },
                { "Swim", static_cast<int>(DetourNavigator::Flag_swim) },
                { "OpenDoor", static_cast<int>(DetourNavigator::Flag_openDoor) },
                { "UsePathgrid", static_cast<int>(DetourNavigator::Flag_usePathgrid) },
            });
        pushConstants(lua, "COLLISION_SHAPE_TYPE",
            {
                { "Aabb", static_cast<int>(DetourNavigator::CollisionShapeType::Aabb) },
                { "RotatingBox", static_cast<int>(DetourNavigator::CollisionShapeType::RotatingBox) },
                { "Cylinder", static_cast<int>(DetourNavigator::CollisionShapeType::Cylinder) },
            });
        pushConstants(lua, "FIND_PATH_STATUS",
            {
                { "Success", static_cast<int>(DetourNavigator::Status::Success) },
                { "PartialPath", static_cast<int>(DetourNavigator::Status::PartialPath) },
                { "NavMeshNotFound", static_cast<int>(DetourNavigator::Status::NavMeshNotFound) },
                { "StartPolygonNotFound", static_cast<int>(DetourNavigator::Status::StartPolygonNotFound) },
                { "EndPolygonNotFound", static_cast<int>(DetourNavigator::Status::EndPolygonNotFound) },
                { "TargetPolygonNotFound", static_cast<int>(DetourNavigator::Status::TargetPolygonNotFound) },
                { "MoveAlongSurfaceFailed", static_cast<int>(DetourNavigator::Status::MoveAlongSurfaceFailed) },
                { "FindPathOverPolygonsFailed", static_cast<int>(DetourNavigator::Status::FindPathOverPolygonsFailed) },
                { "InitNavMeshQueryFailed", static_cast<int>(DetourNavigator::Status::InitNavMeshQueryFailed) },
                { "FindStraightPathFailed", static_cast<int>(DetourNavigator::Status::FindStraightPathFailed) },
            });

        LuaUtil::wrapReadOnly(lua);
    }
}
