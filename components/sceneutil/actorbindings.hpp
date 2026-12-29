#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP

#include <components/render/rig.hpp>
#include <components/render/texture.hpp>

#include <memory>

namespace Render
{
    struct StaticModel;
}
namespace Resource
{
    struct SceneModel;
}

namespace SceneUtil
{
    struct JointBindings;
    class ControllerSource;
    class TextKeyMap;

    // Each model owns its file-local node order. Actor indices remain stable across equipment changes.
    class ActorBindings
    {
    public:
        using Index = Render::SceneIndex;
        explicit ActorBindings(std::shared_ptr<Resource::SceneModel> model);
        void setPartClock(Index handle, std::shared_ptr<ControllerSource> clock, bool force = false);
        const TextKeyMap* textKeys(Index handle) const;
        void finishPose(double time, float clipTime);
        template <class F>
        void forEachModel(F&& visit) const
        {
            for (const auto& [key, branch] : mBranches)
                visit(*branch.mModel, std::span<const Index>(branch.mNodes));
        }
        float trackTime(Index id, bool autoplay, double time, float clipTime) const;
        Resource::SceneModel* model() const { return mModel.get(); }
        Index mount(Index parent, std::shared_ptr<Resource::SceneModel> model, const glm::dmat4& local);
        Index find(std::string_view name, Index root = {}) const;
        void hide(Index id);
        Resource::SceneModel* partModel(Index id) const;
        std::string_view name(Index id) const;
        std::shared_ptr<const Render::StaticModel> presentation(float alpha = 1.f, const Render::TexturePtr& glow = {},
            glm::vec3 color = glm::vec3(1.f), const Render::TextureFrames& frames = {});
        void unmount(Index part);
        JointBindings joints() const;
        bool owns(Index root, Index descendant) const;
        const Render::ActorScene& scene() const { return mScene; }
        void publish(Index index, const glm::dmat4& matrix);
        std::span<const Index> order() const { return mOrder; }
        std::uint64_t revision() const { return mRevision; }

    private:
        std::shared_ptr<Resource::SceneModel> mModel;
        Render::ActorScene mScene;
        struct Skin
        {
            size_t mShape;
            Index mCancel;
            std::vector<Index> mBones;
        };
        struct Branch
        {
            std::shared_ptr<Resource::SceneModel> mModel;
            std::vector<Index> mNodes;
            std::vector<Skin> mSkins;
            std::shared_ptr<ControllerSource> mClock;
            bool mForceClock = false;
        };
        void addBranch(std::shared_ptr<Resource::SceneModel> model, Index owner, bool base);
        glm::dmat4 branchMatrix(Index id, size_t owner) const;
        std::unordered_map<size_t, Branch> mBranches;
        // Actor slots can be recycled. A branch keeps its own file-local index order.
        std::unordered_map<size_t, std::pair<size_t, size_t>> mNodeLocations;
        std::vector<Index> mOrder;
        std::unordered_map<std::string, std::vector<Index>, Misc::StringUtils::CiHash, Misc::StringUtils::CiEqual>
            mGroups;
        std::uint64_t mRevision = 0;
        bool mTransparent = false;
        bool mGlowing = false;
        std::uint64_t mPresentedRevision = 0;
        std::vector<size_t> mOffsets;
        std::shared_ptr<Resource::SceneModel> mPresentation;
    };

    struct JointBindings
    {
        Render::Rig mRig;
        std::vector<Render::SceneIndex> mIndices;
    };
}

#endif
