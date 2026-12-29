#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_OSGACONTROLLER_HPP
#define NUMIDIUM_COMPONENTS_SCENEUTIL_OSGACONTROLLER_HPP

#include <osg/Node>
#include <osg/NodeVisitor>
#include <osg/ref_ptr>
#include <osgAnimation/UpdateMatrixTransform>

#include "keyframe.hpp"
#include "nodecallback.hpp"

#include <components/resource/animation.hpp>

namespace SceneUtil
{
    struct EmulatedAnimation
    {
        float mStartTime;
        float mStopTime;
        std::string mName;
    };

    // The animation player samples named matrix tracks directly by scene index.
    class OsgAnimationController : public SceneUtil::KeyframeController
    {
    public:
        OsgAnimationController() = default;
        OsgAnimationController(const OsgAnimationController& copy, const osg::CopyOp& copyop);
        META_Object(SceneUtil, OsgAnimationController)

        osg::Vec3f getTranslation(float time) const override;
        std::optional<osg::Matrixf> sample(float time, std::string_view name) const;
        osg::Matrixf getTransformForNode(float time, std::string_view name) const
        {
            return sample(time, name).value_or(osg::Matrixf::identity());
        }

        /// @brief Sets details of the animations
        void setEmulatedAnimations(const std::vector<EmulatedAnimation>& emulatedAnimations);

        /// @brief Adds an animation track to a model
        void addMergedAnimationTrack(osg::ref_ptr<Resource::Animation> animationTrack);

    private:
        std::vector<osg::ref_ptr<Resource::Animation>>
            mMergedAnimationTracks; // Used only by osgAnimation-based formats (e.g. dae)
        std::vector<EmulatedAnimation> mEmulatedAnimations;
    };
}

#endif
