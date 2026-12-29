#ifndef NUMIDIUM_MWRENDER_WEAPONANIMATION_H
#define NUMIDIUM_MWRENDER_WEAPONANIMATION_H

#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <components/sceneutil/controllersource.hpp>

#include "../mwworld/ptr.hpp"
#include "animation.hpp"

namespace MWRender
{

    class RotateController;

    class WeaponAnimationTime : public SceneUtil::ControllerSource
    {
    private:
        Animation* mAnimation;
        std::string mWeaponGroup;
        float mStartTime;
        bool mRelativeTime;

    public:
        WeaponAnimationTime(Animation* animation)
            : mAnimation(animation)
            , mStartTime(0)
            , mRelativeTime(false)
        {
        }
        void setGroup(const std::string& group, bool relativeTime);
        void updateStartTime();

        float getValue(double simulationTime) override;
    };

    /// Handles attach & release of projectiles for ranged weapons
    class WeaponAnimation
    {
    public:
        explicit WeaponAnimation(Animation& owner);
        virtual ~WeaponAnimation();

        /// @note If no weapon (or an invalid weapon) is equipped, this function is a no-op.
        void attachArrow(const MWWorld::Ptr& actor);

        void detachArrow(MWWorld::Ptr actor);

        std::optional<Misc::Vec3f> attachmentPosition(bool ammunition);

        /// @note If no weapon (or an invalid weapon) is equipped, this function is a no-op.
        void releaseArrow(MWWorld::Ptr actor, float attackStrength, float attackWindUp);

        void addControllers();

        void deleteControllers();

        /// Configure controllers, should be called every animation frame.
        void configureControllers(float characterPitchRadians);

    protected:
        Animation& mOwner;
        PartHolderPtr mAmmunition;

        std::shared_ptr<RotateController> mSpineControllers[2];

        void setControllerRotate(const Misc::Rotation& rotate);
        void setControllerEnabled(bool enabled);

        virtual Render::SceneIndex getArrowBone() = 0;
        virtual const PartHolder* weaponPart() const = 0;
        virtual Resource::ResourceSystem* getResourceSystem() = 0;

        virtual void showWeapon(bool show) = 0;

        /// A relative factor (0-1) that decides if and how much the skeleton should be pitched
        /// to indicate the facing orientation of the character, for ranged weapon aiming.
        float mPitchFactor;
    };

}

#endif
