#ifndef NUMIDIUM_MWRENDER_INTERIORSCENE_HPP
#define NUMIDIUM_MWRENDER_INTERIORSCENE_HPP

#include "worldpresenter.hpp"

namespace MWRender
{
    // Owns one camera attachment. Preparation never exposes a partial scene to traversal.
    class InteriorScene
    {
    public:
        InteriorScene(WorldPresenter& presenter, Resource::ResourceSystem& resources,
            const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior, std::string_view normalMapPattern);
        ~InteriorScene();
        void attach();
        void setActors(std::shared_ptr<Render::SceneSource> actors);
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
