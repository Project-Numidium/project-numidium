#ifndef NUMIDIUM_MWRENDER_REPLICAACTORRENDERER_HPP
#define NUMIDIUM_MWRENDER_REPLICAACTORRENDERER_HPP

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>

struct lua_State;
namespace LuaV2
{
    class World;
    struct Movement;
    struct ReplicaCell;
}
namespace Resource
{
    class ResourceSystem;
}
namespace Render
{
    class SceneSource;
}

namespace MWRender
{
    class ReplicaActorRenderer
    {
    public:
        ReplicaActorRenderer(lua_State* lua, std::string_view policy, Resource::ResourceSystem& resources);
        ~ReplicaActorRenderer();
        std::shared_ptr<Render::SceneSource> source() const;
        void clearEffects();
        void updateEffect(unsigned id, std::string_view mesh, std::string_view sequence,
            const glm::dmat4& placement, float elapsed);
        bool getPosition(const std::string& id, glm::dvec3& feet) const;
        void update(lua_State* lua, const LuaV2::World& replica, std::span<const LuaV2::ReplicaCell> cells,
            std::string_view local, float dt, double snapshotInterval, const glm::dmat4& camera, glm::dvec3 feet,
            double yaw, const LuaV2::Movement& movement, bool showBody, bool grounded, float verticalVelocity,
            std::string_view focus, float pausedElapsed, float focusBlend);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
