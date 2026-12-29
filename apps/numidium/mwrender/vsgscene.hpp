#ifndef NUMIDIUM_MWRENDER_VSGSCENE_HPP
#define NUMIDIUM_MWRENDER_VSGSCENE_HPP

#include "interiorscene.hpp"

#include <memory>
#include <vsg/app/Camera.h>
#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>
#include <vsg/nodes/Group.h>

namespace MWRender
{
    struct SceneGraphs;
    struct VsgOptions;

    class VsgScene final : public InteriorLayer
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        VsgScene(const VsgOptions& options, VkExtent2D extent, VkFormat format);
        VsgScene(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
            const EsmLoader::Interior& interior, std::string_view normalSuffix, VkExtent2D extent, VkFormat format,
            bool indirect);
        ~VsgScene() override;
        bool hasModel(std::uint32_t id) const override;
        void update(std::uint32_t id, bool enabled, const Physics::Transform& pose, float scale) override;
        void updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts) override;
        void setCamera(const Render::CameraView& view, const Render::Perspective& projection) override;
        void drawCollision(const Physics::Scene& scene) override;
        void setEffects(std::shared_ptr<Render::SceneSource> effects);
        void setActors(std::shared_ptr<Render::SceneSource> actors) override;
        void updateGrid(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
            const EsmLoader::Interior& lighting, std::string_view normalSuffix) override;
        void setExterior(unsigned mask, const ExteriorFrame& frame, const EsmLoader::Interior& lighting) override;
        bool exterior() const;
        vsg::ref_ptr<vsg::Group> mapRoot() const;
        bool prepareEffects(VkExtent2D extent, bool drawMap);
        void attach(const SceneGraphs& graphs, vsg::RenderGraph& output);
        bool updateScene(Render::FrameTime time);
        const Render::DebugGeometry& debugGeometry() const;
        vsg::ref_ptr<vsg::Group> compute() const;
        vsg::ref_ptr<vsg::Group> root() const;
        vsg::ref_ptr<vsg::Camera> camera() const;
        void update(double seconds);
    };
}

#endif
