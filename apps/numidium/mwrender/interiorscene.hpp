#ifndef NUMIDIUM_MWRENDER_INTERIORSCENE_HPP
#define NUMIDIUM_MWRENDER_INTERIORSCENE_HPP

#include <components/physics/types.hpp>
#include <components/render/scene.hpp>
#include <memory>
#include <span>

namespace osg
{
    class Group;
}
namespace osgViewer
{
    class Viewer;
}
namespace Physics
{
    class Scene;
}
namespace Resource
{
    class ResourceSystem;
}
namespace EsmLoader
{
    struct CellContent;
    struct Interior;
}

namespace MWRender
{
    // Owns one camera attachment. Preparation never exposes a partial scene to traversal.
    class InteriorScene
    {
    public:
        InteriorScene(osgViewer::Viewer& viewer, Resource::ResourceSystem& resources,
            const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern);
        ~InteriorScene();
        void attach();
        osg::Group& actorRoot();
        void drawCollision(const Physics::Scene& scene);
        void update(std::uint32_t id, bool enabled, const Physics::Transform& transform);
        void updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts);
        void setCamera(const Render::CameraView& view, Render::Perspective projection);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
