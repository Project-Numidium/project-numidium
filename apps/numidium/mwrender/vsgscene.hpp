#ifndef NUMIDIUM_MWRENDER_VSGSCENE_HPP
#define NUMIDIUM_MWRENDER_VSGSCENE_HPP

#include "interiorscene.hpp"

#include <memory>
#include <vsg/app/Camera.h>
#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>
#include <vsg/nodes/Group.h>

namespace osg
{
    class FrameStamp;
}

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
        void setLegacyLayer(bool visible, osg::Texture* depth) override;
        void setEffects(osg::Camera& camera, std::span<osg::Group* const> effects);
        void setActors(osg::Camera& camera, std::span<osg::Group* const> roots) override;
        void updateGrid(Resource::ResourceSystem& resources, const EsmLoader::CellContent& cell,
            const EsmLoader::Interior& lighting, std::string_view normalSuffix) override;
        void setExterior(osg::Camera& camera, const ExteriorFrame& frame, const EsmLoader::Interior& lighting) override;
        bool exterior() const;
        bool prepareEffects(VkExtent2D extent);
        void attach(const SceneGraphs& graphs, vsg::RenderGraph& output, vsg::ref_ptr<vsg::Node> background);
        bool updateScene(unsigned frame, osg::FrameStamp* stamp);
        bool legacyVisible() const;
        osg::Texture* depth() const;
        std::span<const vsg::vec3> lines() const;
        vsg::ref_ptr<vsg::Group> compute() const;
        vsg::ref_ptr<vsg::Group> root() const;
        vsg::ref_ptr<vsg::Camera> camera() const;
        void update(double seconds);
    };
}

#endif
