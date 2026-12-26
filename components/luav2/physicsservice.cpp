#include "physicsservice.hpp"
#include "datatypes/math.hpp"

#include "worldbindings.hpp"

#include <components/lua/binding.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        int raycast(lua_State* lua);
        int spherecast(lua_State* lua);
        int capsulecast(lua_State* lua);
        int overlapsCapsule(lua_State* lua);

        int collisionHalfExtents(lua_State* lua)
        {
            auto* view = static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto path = checkString(lua, 2);
            if (!view || !view->world().mCollisionHalfExtents || path.empty())
                return 0;
            const auto half = view->world().mCollisionHalfExtents(path);
            if (half.mX == 0 && half.mY == 0 && half.mZ == 0)
                return 0;
            Math::push(lua, Math::vector3(half));
            return 1;
        }

        void addQueries(lua_State* lua, Physics::Cast& cast, WorldBindings* view, ClientRaycast* client,
            std::string_view cell)
        {
            const auto pushContext = [&] {
                lua_pushlightuserdata(lua, &cast);
                lua_pushlightuserdata(lua, view);
                lua_pushlightuserdata(lua, client);
                pushString(lua, cell);
            };
            pushContext();
            setFunction<raycast>(lua, "Raycast", 4);
            pushContext();
            setFunction<spherecast>(lua, "Spherecast", 4);
            pushContext();
            setFunction<capsulecast>(lua, "Capsulecast", 4);
            pushContext();
            setFunction<overlapsCapsule>(lua, "OverlapsCapsule", 4);
            lua_pushlightuserdata(lua, view);
            setFunction<collisionHalfExtents>(lua, "GetCollisionHalfExtents", 1);
        }
    }

    void registerPhysicsService(Runtime& runtime, Role role, WorldBindings& view)
    {
        auto& world = view.world();
        if (world.mCast || !world.mPhysicsCell.empty())
            runtime.registerService(role, "PhysicsService", [&](lua_State* lua) {
                addQueries(lua, world.mCast, &view, &world.mClientRaycast, {});
            });
    }

    void pushPhysicsService(lua_State* lua, Physics::Cast& cast, WorldBindings* view, ClientRaycast* client,
        std::string_view cell)
    {
        lua_newtable(lua);
        addQueries(lua, cast, view, client, cell);
        lua_setreadonly(lua, -1, true);
    }

    Physics::Query readRay(lua_State* lua)
    {
        if (!testUserdata(lua, 2, Math::name<Math::Ray>()))
            return { Math::readPoint(lua, 2, 1e8), Math::readPoint(lua, 3, 1e8) };

        const auto& ray = Math::read<Math::Ray>(lua, 2);
        const auto point = [](const Math::Vector3& value) -> Physics::Point {
            if (glm::any(glm::greaterThan(glm::abs(value), Math::Vector3(1e8))))
                throw std::invalid_argument("Invalid ray endpoint");
            return { static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z) };
        };
        return { point(ray.mOrigin), point(ray.destination()) };
    }

    int pushRaycastResult(lua_State* lua, const Physics::Query& query, const std::optional<Physics::Hit>& hit,
        WorldBindings* view, std::string_view objectId)
    {
        if (!hit)
        {
            lua_pushnil(lua);
            return 1;
        }
        lua_createtable(lua, 0, 6);
        const double length = glm::distance(Math::vector3(query.mFrom), Math::vector3(query.mTo));
        lua_pushnumber(lua, length * hit->mFraction);
        lua_setfield(lua, -2, "Distance");
        if (view && (!objectId.empty() || hit->mBodyId))
        {
            if (!objectId.empty())
            {
                pushString(lua, objectId);
                lua_setfield(lua, -2, "ObjectId");
            }
            const auto object = objectId.empty() ? view->world().find(std::to_string(*hit->mBodyId))
                                                 : view->world().find(objectId);
            if (object && isA(object->mState.mKind, "WorldObject"))
            {
                view->push(lua, object);
                lua_setfield(lua, -2, "Object");
            }
        }
        Math::push(lua, Math::vector3(hit->mPosition));
        lua_setfield(lua, -2, "Position");
        Math::push(lua, Math::vector3(hit->mNormal));
        lua_setfield(lua, -2, "Normal");
        lua_pushnumber(lua, hit->mFraction);
        lua_setfield(lua, -2, "Fraction");
        lua_setreadonly(lua, -1, true);
        return 1;
    }

    namespace
    {
        struct Options
        {
            bool mIgnoreActors = true;
            bool mVisual = false;
            ObjectPtr mObserver;
            std::optional<std::set<std::string, std::less<>>> mInclude;
            std::optional<std::set<std::string, std::less<>>> mExclude;

            bool accepts(std::string_view id) const
            {
                return (!mInclude || mInclude->contains(id)) && (!mExclude || !mExclude->contains(id));
            }
        };

        Options readOptions(lua_State* lua, int index, WorldBindings* view)
        {
            Options options;
            if (lua_isnoneornil(lua, index))
                return options;
            if (!lua_istable(lua, index))
                throw std::invalid_argument("Expected raycast options");
            lua_rawgetfield(lua, index, "Visual");
            options.mVisual = !lua_isnil(lua, -1) && checkBoolean(lua, -1);
            lua_pop(lua, 1);
            lua_rawgetfield(lua, index, "IgnoreActors");
            options.mIgnoreActors = lua_isnil(lua, -1) || checkBoolean(lua, -1);
            lua_pop(lua, 1);
            lua_rawgetfield(lua, index, "Observer");
            if (!lua_isnil(lua, -1))
            {
                if (!view)
                    throw std::invalid_argument("Observer requires a world");
                options.mObserver = checkObject(lua, -1, *view);
                if (!isA(options.mObserver->mState.mKind, "Actor"))
                    throw std::invalid_argument("Expected an actor as Observer");
            }
            lua_pop(lua, 1);
            const auto readList = [&](const char* key, auto& list) {
                lua_rawgetfield(lua, index, key);
                if (!lua_isnil(lua, -1))
                {
                    if (!view || !lua_istable(lua, -1))
                        throw std::invalid_argument("Expected an array of world objects in a world script");
                    list.emplace();
                    lua_pushnil(lua);
                    while (lua_next(lua, -2))
                    {
                        const auto node = checkObject(lua, -1, *view);
                        if (!isA(node->mState.mKind, "WorldObject"))
                            throw std::invalid_argument("Expected a world object");
                        list->insert(node->mState.mId);
                        lua_pop(lua, 1);
                    }
                }
                lua_pop(lua, 1);
            };
            readList("Include", options.mInclude);
            readList("Exclude", options.mExclude);
            return options;
        }

        int query(lua_State* lua, Physics::Query cast, int optionsIndex)
        {
            auto& scene = *static_cast<Physics::Cast*>(lua_touserdata(lua, lua_upvalueindex(1)));
            auto* view = static_cast<WorldBindings*>(lua_touserdata(lua, lua_upvalueindex(2)));
            auto* client = static_cast<ClientRaycast*>(lua_touserdata(lua, lua_upvalueindex(3)));
            const auto options = readOptions(lua, optionsIndex, view);
            cast.mVisual = options.mVisual;
            if (cast.mVisual && cast.mRadius > 0)
                throw std::invalid_argument("Visual geometry is only available for rays");
            if (cast.mRadius > 1e5f || cast.mHeight > 2e5f || !(cast.mHeight == 0 || cast.mHeight >= 2 * cast.mRadius))
                throw std::invalid_argument("Invalid cast dimensions");

            ObjectFilter accepts;
            if (options.mInclude || options.mExclude)
                accepts = [&](std::string_view id) { return options.accepts(id); };
            std::optional<Physics::Hit> hit;
            std::string id;
            if (client && *client)
            {
                if (const auto result = (*client)(cast, options.mIgnoreActors, accepts))
                {
                    hit = result->mHit;
                    id = result->mObjectId;
                }
            }
            else if (view)
            {
                auto& world = view->world();
                const auto& observer = options.mObserver;
                std::string_view cell = lua_tostring(lua, lua_upvalueindex(4));
                if (cell.empty())
                    cell = observer ? observer->mState.mParent : world.mPhysicsCell;
                if (observer && !sharesSpace(cell, observer->mState.mParent))
                    throw std::invalid_argument("Observer is outside the query space");

                const auto visible = world.collisionFilter(observer);
                const Physics::BodyFilter filter = [&](std::uint32_t body) {
                    return (!visible || visible(body)) && (!accepts || accepts(std::to_string(body)));
                };
                if (visible || accepts)
                    cast.mFilter = &filter;
                const auto& geometry = observer ? world.castFor(cell) : scene;
                if (geometry)
                    hit = geometry(cast);
                if (!options.mIgnoreActors)
                {
                    for (const auto& [key, actor] : world.actors())
                    {
                        const auto& state = actor->mState;
                        if (!sharesSpace(cell, state.mParent) || !isSolidActor(state) || !options.accepts(key)
                            || (observer && !world.mReplication.interacts(observer, actor)))
                            continue;
                        const auto candidate = Physics::castActor(cast, { state.mPosition, state.mBounds });
                        if (candidate && (!hit || candidate->mFraction < hit->mFraction))
                        {
                            hit = candidate;
                            id = key;
                        }
                    }
                }
            }
            else if (scene)
                hit = scene(cast);
            if (cast.mOverlap)
            {
                lua_pushboolean(lua, hit.has_value());
                return 1;
            }
            return pushRaycastResult(lua, cast, hit, view, id);
        }

        int raycast(lua_State* lua)
        {
            const bool ray = testUserdata(lua, 2, Math::name<Math::Ray>()) != nullptr;
            return query(lua, readRay(lua), ray ? 3 : 4);
        }

        float readRadius(lua_State* lua, int index = 4)
        {
            const auto radius = static_cast<float>(checkNumber(lua, index));
            if (!(radius > 0))
                throw std::invalid_argument("Expected a positive radius");
            return radius;
        }

        int spherecast(lua_State* lua)
        {
            return query(lua, { Math::readPoint(lua, 2), Math::readPoint(lua, 3), readRadius(lua) }, 5);
        }

        int overlapsCapsule(lua_State* lua)
        {
            const auto center = Math::readPoint(lua, 2);
            const auto radius = readRadius(lua, 3);
            const auto height = static_cast<float>(checkNumber(lua, 4));
            if (!(height >= 2 * radius))
                throw std::invalid_argument("Capsule height must include both ends");
            return query(lua, { center, center, radius, height, true }, 5);
        }

        int capsulecast(lua_State* lua)
        {
            const float radius = readRadius(lua);
            const auto height = static_cast<float>(checkNumber(lua, 5));
            if (!(height >= 2 * radius))
                throw std::invalid_argument("Capsule height must include both ends");
            return query(lua, { Math::readPoint(lua, 2), Math::readPoint(lua, 3), radius, height }, 6);
        }
    }
}
