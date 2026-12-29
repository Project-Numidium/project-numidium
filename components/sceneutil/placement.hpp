#ifndef NUMIDIUM_SCENEUTIL_PLACEMENT_HPP
#define NUMIDIUM_SCENEUTIL_PLACEMENT_HPP

#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>
#include <components/render/scenesource.hpp>
#include <glm/mat4x4.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Render
{
    struct StaticModel;
    struct MeshHit;
    struct HierarchySnapshot;
}

namespace SceneUtil
{
    class Placement;
    using PlacementPtr = std::shared_ptr<Placement>;

    // Gameplay still exchanges OSG math values. No scene node, visitor or parent
    // pointer is needed to publish a placement or query its model.
    class Placement
    {
        Misc::Vec3f mPosition{}, mScale{ 1, 1, 1 };
        Misc::Rotation mAttitude;
        mutable std::optional<glm::dmat4> mMatrix;
        unsigned mMask = ~0u;
        std::shared_ptr<const Render::StaticModel> mModel;
        bool mPresent = false;
        std::vector<PlacementPtr> mChildren;
        std::uint64_t mId, mFirst = 0;

        friend class PlacementSource;

    public:
        Placement();
        Placement(const Placement&) = delete;
        Placement& operator=(const Placement&) = delete;
        const Misc::Vec3f& getPosition() const { return mPosition; }
        const Misc::Rotation& getAttitude() const { return mAttitude; }
        const Misc::Vec3f& getScale() const { return mScale; }
        unsigned getNodeMask() const { return mMask; }
        void setPosition(const Misc::Vec3f& p)
        {
            mPosition = p;
            mMatrix.reset();
        }
        void setAttitude(const Misc::Rotation& q)
        {
            mAttitude = q;
            mMatrix.reset();
        }
        void setScale(const Misc::Vec3f& s)
        {
            mScale = s;
            mMatrix.reset();
        }
        void setNodeMask(unsigned mask) { mMask = mask; }
        const glm::dmat4& matrix() const;
        void setStaticModel(std::shared_ptr<const Render::StaticModel> model, bool present = false);
        const Render::StaticModel* staticModel() const { return mModel.get(); }
        const Render::StaticModel* presentedModel() const { return mPresent ? mModel.get() : nullptr; }
        void addChild(const PlacementPtr& child);
        void removeChild(const PlacementPtr& child);
        const auto& children() const { return mChildren; }
        Misc::Boundsf bounds(unsigned mask = ~0u) const;
        std::optional<Render::MeshHit> pick(const glm::dvec3& from, const glm::dvec3& to, unsigned mask) const;
    };

    class PlacementSource final : public Render::SceneSource
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        PlacementSource();
        ~PlacementSource();
        void setRoots(std::span<const PlacementPtr> roots, unsigned mask = ~0u);
        const Render::Hierarchy& sample(Render::FrameTime time) override;
        const Placement* source(size_t index) const;
        Render::HierarchySnapshot snapshot();
        // Capture transforms before scheduling a worker. Only for immutable scenery models.
        static std::function<Render::Hierarchy()> capturePages(
            std::span<const PlacementPtr> roots, unsigned frame, unsigned mask);
    };
}
#endif
