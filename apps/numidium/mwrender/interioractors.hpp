#ifndef NUMIDIUM_MWRENDER_INTERIORACTORS_HPP
#define NUMIDIUM_MWRENDER_INTERIORACTORS_HPP

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <string_view>

struct lua_State;
namespace LuaV2
{
    class World;
    struct Movement;
}
namespace Resource
{
    class ResourceSystem;
}
namespace Render
{
    struct Hierarchy;
}

namespace MWRender
{
    class InteriorActors
    {
    public:
        InteriorActors(
            lua_State* lua, std::string_view policy, Resource::ResourceSystem& resources, Render::Hierarchy& parent);
        ~InteriorActors();
        void update(lua_State* lua, const LuaV2::World& replica, std::string_view cell, std::string_view local,
            float dt, double snapshotInterval, const glm::dmat4& camera, glm::dvec3 feet, double yaw,
            const LuaV2::Movement& movement, bool showBody, bool grounded, float verticalVelocity);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
