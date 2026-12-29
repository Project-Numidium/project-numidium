#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_ACTORBINDINGS_HPP

#include <components/render/rig.hpp>

#include <osg/MatrixTransform>

namespace SceneUtil
{
    // Controller endpoints are borrowed from the simulation root. Re-index after a structural change.
    struct JointBindings
    {
        Render::Rig mRig;
        std::vector<osg::MatrixTransform*> mSources;
    };

    using NodeMap = std::unordered_map<std::string, osg::ref_ptr<osg::MatrixTransform>, Misc::StringUtils::CiHash,
        Misc::StringUtils::CiEqual>;

    // Compose the live controller transforms on the first parent path, including the optional root.
    glm::dmat4 actorTransform(const osg::Node& node, const osg::Node* root = nullptr);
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
