#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_FRAMEEXTRACTOR_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_FRAMEEXTRACTOR_HPP

#include <components/render/scenesource.hpp>

#include <glm/vec3.hpp>
#include <osg/BoundingBox>
#include <vector>

#include <cstdint>
#include <memory>
#include <span>

namespace osg
{
    class Node;
    class Group;
    class FrameStamp;
}

namespace Render
{
    struct Hierarchy;
    struct HierarchySnapshot;
}

namespace SceneUtil
{
    Render::HierarchySnapshot describeHierarchy(const osg::Node& root);

    // The page selector supplies the active roots for a procedural branch of the world.
    struct QueryPages
    {
        const osg::Node* mBranch = nullptr;
        std::vector<osg::Group*> mRoots;
    };

    struct SceneHit
    {
        std::vector<osg::Node*> mPath;
        glm::dvec3 mPosition, mNormal;
        double mFraction;
        unsigned mFirstVertex;
    };

    std::vector<SceneHit> querySegment(osg::Node& root, const glm::dvec3& from, const glm::dvec3& to,
        unsigned mask, unsigned frame, const QueryPages& pages = {});
    osg::BoundingBox sceneBounds(const osg::Node& root, unsigned mask, bool uncached = false);

    // Adapter for simulation objects that still expose their attachment slots and controllers through OSG.
    // The returned hierarchy owns the render data and never calls back into the simulation during traversal.
    class SceneBinding final : public Render::SceneSource
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        SceneBinding();
        ~SceneBinding();
        void setRoots(std::span<osg::Group* const> roots, unsigned mask);
        void setRoot(osg::Node& node);
        const Render::Hierarchy& update(unsigned frame, osg::FrameStamp* simulation = nullptr);
        const Render::Hierarchy& sample(Render::FrameTime time) override;
        static std::shared_ptr<const Render::Hierarchy> capture(osg::Node& node);
        osg::Node* source(std::size_t index) const;
        std::uint64_t id(const osg::Node* node) const;
    };
}

#endif
