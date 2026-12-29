#ifndef NUMIDIUM_MECHANICS_OBSTACLE_H
#define NUMIDIUM_MECHANICS_OBSTACLE_H

#include "apps/numidium/mwworld/movementdirection.hpp"
#include <components/misc/vector.hpp>

#include <components/navigation/steering.hpp>

namespace MWWorld
{
    class Ptr;
    class ConstPtr;
}

namespace MWMechanics
{
    struct Movement;

    /// tests actor's proximity to a closed door by default
    bool proximityToDoor(const MWWorld::Ptr& actor, float minDist);

    /// Returns door pointer within range. No guarantee is given as to which one
    /** \return Pointer to the door, or empty pointer if none exists **/
    const MWWorld::Ptr getNearbyDoor(const MWWorld::Ptr& actor, float minDist);

    class ObstacleCheck : public Navigation::Obstacle
    {
    public:
        // Updates internal state, call each frame for moving actor
        void update(const MWWorld::Ptr& actor, const Misc::Vec3f& destination, float duration,
            MWWorld::MovementDirectionFlags supportedMovementDirection);

        // change direction to try to fix "stuck" actor
        void takeEvasiveAction(Movement& actorMovement) const;
    };
}

#endif
