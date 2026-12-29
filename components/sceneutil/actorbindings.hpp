#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP

#include <components/render/rig.hpp>

#include <osg/MatrixTransform>

namespace Resource
{
    struct SceneModel;
}

namespace SceneUtil
{
    struct JointBindings;
    class ControllerVisitor;

    // The compatibility endpoints mirror the indexed scene for legacy effects and picking.
    class ActorBindings
    {
    public:
        using Index = Render::SceneIndex;
        explicit ActorBindings(osg::Node& root);
        explicit ActorBindings(std::shared_ptr<Resource::SceneModel> model);
        Resource::SceneModel* model() const { return mModel.get(); }
        Index mount(osg::Group& parent, osg::Node& part);
        void unmount(Index part);
        void visitControllers(Index root, ControllerVisitor& visitor) const;
        Index index(const osg::Node& node) const;
        osg::Node* node(Index index) const;
        osg::Group* group(std::string_view name, Index root = {}) const;
        JointBindings joints(bool bonesOnly = false) const;
        bool owns(Index root, Index descendant) const;
        const Render::ActorScene& scene() const { return mScene; }
        void publish(Index index, const glm::dmat4& matrix);
        std::span<const Index> order() const { return mOrder; }
        std::uint64_t revision() const { return mRevision; }

    private:
        Index append(osg::Node& root, Index owner);
        std::shared_ptr<Resource::SceneModel> mModel;
        Render::ActorScene mScene;
        std::vector<osg::ref_ptr<osg::Node>> mSources;
        std::unordered_map<const osg::Node*, Index> mIndices;
        std::vector<Index> mOrder;
        std::unordered_map<size_t, Index> mMounts;
        std::unordered_map<std::string, std::vector<Index>, Misc::StringUtils::CiHash, Misc::StringUtils::CiEqual>
            mGroups;
        std::uint64_t mRevision = 0;
    };

    // Controller endpoints are borrowed from the simulation root. Re-index after a structural change.
    struct JointBindings
    {
        Render::Rig mRig;
        std::vector<osg::MatrixTransform*> mSources;
        std::vector<Render::SceneIndex> mIndices;
    };

    using NodeMap = std::unordered_map<std::string, osg::ref_ptr<osg::MatrixTransform>, Misc::StringUtils::CiHash,
        Misc::StringUtils::CiEqual>;

    NodeMap mapJoints(const JointBindings& bindings);
    void stripSkin(osg::Node& root);
    void removeDrawables(osg::Node& root, std::string_view prefix);
    JointBindings indexJoints(osg::Node& root, bool bonesOnly = false);
    osg::Group* findGroup(osg::Node& root, std::string_view name);
    const osg::Group* findGroup(const osg::Node& root, std::string_view name);
    std::vector<const osg::Node*> selectSkins(const osg::Node& root, std::string_view filter);
    void injectBones(osg::Node& root, const osg::Node& source, std::string_view marker);
}

#endif
