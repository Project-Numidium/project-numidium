#ifndef GAME_MWRENDER_CAMERA_H
#define GAME_MWRENDER_CAMERA_H

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <optional>
#include <string>

#include <glm/mat4x4.hpp>

#include "../mwworld/ptr.hpp"

namespace Render
{
    struct CameraView;
    struct Perspective;
}

namespace MWRender
{
    class NpcAnimation;

    /// \brief Camera control
    class Camera
    {
    public:
        enum class Mode : int
        {
            Static = 0,
            FirstPerson = 1,
            ThirdPerson = 2,
            Vanity = 3,
            Preview = 4
        };

        // Shared with the version-0 distance save reader and legacy camera override tags.
        struct Controller
        {
            Mode mPrimary = Mode::FirstPerson;
            float mBaseDistance = 192;
            float mTargetDistance = 192;
            bool mModeEnabled = true;
            bool mPreviewEnabled = true;
            bool mZoomEnabled = true;
            bool mOffsetEnabled = true;
            bool mBobbingEnabled = true;
        };
        Controller& controller() { return mController; }
        float getPreferredCameraDistance() const { return mPreferredCameraDistance; }

        Camera();
        ~Camera();

        /// Attach camera to object
        void attachTo(const MWWorld::Ptr& ptr);
        MWWorld::Ptr getTrackingPtr() const { return mTrackingPtr; }

        void setFocalPointTransitionSpeed(float v) { mFocalPointTransitionSpeedCoef = v; }
        float getFocalPointTransitionSpeed() const { return mFocalPointTransitionSpeedCoef; }
        void setFocalPointTargetOffset(const Misc::Vec2d& v);
        Misc::Vec2d getFocalPointTargetOffset() const { return mFocalPointTargetOffset; }
        void instantTransition();
        void showCrosshair(bool v) { mShowCrosshair = v; }

        /// Refresh the view and projection after animation has published the current pose.
        void updateCamera(const Render::Perspective& perspective);
        void updateProjection(const Render::Perspective& perspective);
        Render::CameraView getRenderView() const;

        /// Reset to defaults
        void reset() { setMode(Mode::FirstPerson); }

        void rotateCameraToTrackingPtr();

        float getPitch() const { return mPitch; }
        float getYaw() const { return mYaw; }
        float getRoll() const { return mRoll; }

        void setPitch(float angle, bool force = false);
        void setYaw(float angle, bool force = false);
        void setRoll(float angle) { mRoll = angle; }

        float getExtraPitch() const { return mExtraPitch; }
        float getExtraYaw() const { return mExtraYaw; }
        float getExtraRoll() const { return mExtraRoll; }
        void setExtraPitch(float angle) { mExtraPitch = angle; }
        void setExtraYaw(float angle) { mExtraYaw = angle; }
        void setExtraRoll(float angle) { mExtraRoll = angle; }

        Misc::Rotation getOrient() const;

        /// @param Force view mode switch, even if currently not allowed by the animation.
        void toggleViewMode(bool force = false);
        bool toggleVanityMode(bool enable);

        void applyDeferredPreviewRotationToPlayer(float dt);
        void disableDeferredPreviewRotation() { mDeferredRotationDisabled = true; }

        /// \brief Lowers the camera for sneak.
        void setSneakOffset(float offset);

        void processViewChange();

        void update(float duration, bool paused = false);

        float getCameraDistance() const { return mCameraDistance; }
        void setPreferredCameraDistance(float v) { mPreferredCameraDistance = v; }

        void setAnimation(NpcAnimation* anim);

        Misc::Vec3d getTrackedPosition() const { return mTrackedPosition; }
        const Misc::Vec3d& getPosition() const { return mPosition; }
        void setStaticPosition(const Misc::Vec3d& pos);

        bool isVanityOrPreviewModeEnabled() const { return mMode == Mode::Vanity || mMode == Mode::Preview; }
        Mode getMode() const { return mMode; }
        std::optional<Mode> getQueuedMode() const { return mQueuedMode; }
        void setMode(Mode mode, bool force = true);

        void allowCharacterDeferredRotation(bool v) { mDeferredRotationAllowed = v; }
        void calculateDeferredRotation();
        void setFirstPersonOffset(const Misc::Vec3f& v) { mFirstPersonOffset = v; }
        Misc::Vec3f getFirstPersonOffset() const { return mFirstPersonOffset; }

        int getCollisionType() const { return mCollisionType; }
        void setCollisionType(int collisionType) { mCollisionType = collisionType; }

        const glm::dmat4& getViewMatrix() const { return mViewMatrix; }
        const glm::dmat4& getProjectionMatrix() const { return mProjectionMatrix; }

    private:
        MWWorld::Ptr mTrackingPtr;
        Misc::Vec3d mTrackedPosition;
        float mHeightScale;
        int mCollisionType;

        NpcAnimation* mAnimation;

        // Always 'true' if mMode == `FirstPerson`. Also it is 'true' in `Vanity` or `Preview` modes if
        // the camera should return to `FirstPerson` view after it.
        bool mFirstPersonView;

        Controller mController;
        Mode mMode;
        std::optional<Mode> mQueuedMode;
        bool mVanityAllowed;
        bool mDeferredRotationAllowed;

        bool mProcessViewChange;

        float mHeight;
        float mPitch, mYaw, mRoll;
        float mExtraPitch = 0, mExtraYaw = 0, mExtraRoll = 0;
        bool mLockPitch = false, mLockYaw = false;
        Misc::Vec3d mPosition;
        glm::dmat4 mViewMatrix{ 1.0 };
        glm::dmat4 mProjectionMatrix{ 1.0 };

        float mCameraDistance, mPreferredCameraDistance;

        Misc::Vec3f mFirstPersonOffset{ 0, 0, 0 };

        Misc::Vec2d mFocalPointCurrentOffset;
        Misc::Vec2d mFocalPointTargetOffset;
        float mFocalPointTransitionSpeedCoef;
        bool mSkipFocalPointTransition;

        // This fields are used to make focal point transition smooth if previous transition was not finished.
        float mPreviousTransitionInfluence;
        Misc::Vec2d mFocalPointTransitionSpeed;
        Misc::Vec2d mPreviousTransitionSpeed;
        Misc::Vec2d mPreviousExtraOffset;

        bool mShowCrosshair;

        Misc::Vec3d calculateTrackedPosition() const;
        Misc::Vec3d calculateFirstPersonPosition(const Misc::Vec3d& trackedPosition) const;
        Misc::Vec3d getFocalPointOffset() const;
        void updateFocalPointOffset(float duration);
        void updatePosition();


        // Used to rotate player to the direction of view after exiting preview or vanity mode.
        Misc::Vec3f mDeferredRotation;
        bool mDeferredRotationDisabled;
    };
}

#endif
