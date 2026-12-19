#ifndef NUMIDIUM_COMPONENTS_NAVIGATION_STEERING_HPP
#define NUMIDIUM_COMPONENTS_NAVIGATION_STEERING_HPP

#include <osg/Vec2f>
#include <osg/Vec3f>

#include <algorithm>

namespace Navigation
{
    // Max rotating speed, radian/sec
    inline float getAngularVelocity(const float actorSpeed)
    {
        constexpr float degreesPerFrame = 15.f;
        constexpr int framesPerSecond = 60;
        const float baseAngularVelocity = osg::DegreesToRadians(degreesPerFrame * framesPerSecond);
        const float baseSpeed = 200;
        return baseAngularVelocity * std::max(actorSpeed / baseSpeed, 1.0f);
    }

    float turnDelta(float diff, float speed, float duration, bool smooth);
    float pointTolerance(float speed, float duration, float radius);
    osg::Vec2f smoothMovement(float angle, float distanceSquared);

    struct Directions
    {
        bool mForward = true;
        bool mBack = true;
        bool mLeft = true;
        bool mRight = true;
    };

    class Obstacle
    {
    public:
        Obstacle();
        void clear();
        bool isEvading() const;
        void update(const osg::Vec3f& position, const osg::Vec3f& destination, float speed, float duration,
            Directions directions = {});
        osg::Vec2f evasion() const;

    private:
        enum class WalkState
        {
            Initial,
            Norm,
            CheckStuck,
            Evade,
        };

        WalkState mWalkState = WalkState::Initial;
        float mStateDuration = 0;
        float mInitialDistance = 0;
        std::size_t mEvadeDirectionIndex;
        osg::Vec3f mPrev;
        osg::Vec3f mDestination;
    };
}

#endif
