#ifndef NUMIDIUM_MWPHYSICS_RAYCASTING_H
#define NUMIDIUM_MWPHYSICS_RAYCASTING_H

#include <components/misc/vector.hpp>
#include <components/physics/query.hpp>


#include "../mwworld/ptr.hpp"

#include "collisiontype.hpp"

namespace MWPhysics
{
    class RayCastingResult
    {
    public:
        bool mHit = false;
        Misc::Vec3f mHitPos;
        Misc::Vec3f mHitNormal;
        MWWorld::Ptr mHitObject;
    };

    class RayCastingInterface
    {
    public:
        using ObjectFilter = std::function<bool(const MWWorld::Ptr&)>;
        virtual std::optional<Physics::Hit> castFiltered(
            const Physics::Query& query, int mask, const ObjectFilter& filter, MWWorld::Ptr& object) const = 0;
        virtual ~RayCastingInterface() = default;
        virtual std::optional<Physics::Hit> castWorld(const Physics::Query& query) const = 0;

        /// @param ignore Optional, a list of Ptr to ignore in the list of results. targets are actors to filter for,
        /// ignoring all other actors.
        virtual RayCastingResult castRay(const Misc::Vec3f& from, const Misc::Vec3f& to,
            const std::vector<MWWorld::ConstPtr>& ignore = {}, const std::vector<MWWorld::Ptr>& targets = {},
            int mask = CollisionType_Default, int group = 0xff) const = 0;

        RayCastingResult castRay(const Misc::Vec3f& from, const Misc::Vec3f& to, int mask) const
        {
            return castRay(from, to, {}, {}, mask);
        }

        virtual RayCastingResult castSphere(const Misc::Vec3f& from, const Misc::Vec3f& to, float radius,
            int mask = CollisionType_Default, int group = 0xff) const = 0;

        /// Return true if actor1 can see actor2.
        virtual bool getLineOfSight(const MWWorld::ConstPtr& actor1, const MWWorld::ConstPtr& actor2) const = 0;
    };
}

#endif
