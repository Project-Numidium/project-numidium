#ifndef NUMIDIUM_MWPHYSICS_WORKERQUERIES_HPP
#define NUMIDIUM_MWPHYSICS_WORKERQUERIES_HPP

#include "clientqueries.hpp"
#include <components/misc/vector.hpp>

#include <components/physics/character.hpp>

namespace MWPhysics
{
    // Snapshot the placement table at dispatch. The scheduler joins the batch before
    // owner removal or a scene mutation. Only the step barrier publishes new poses.
    template <class Owner>
    class WorkerQueries
    {
        using Registry = ClientQueries<Owner>;
        using Placement = typename Registry::Placement;
        static constexpr auto sTerrain = Registry::sAnonymous;
        static constexpr auto sWater = sTerrain - 1;
        Physics::WorldQueries& mWorld;
        std::map<const Owner*, std::uint32_t> mIndex;
        std::map<std::uint32_t, Placement> mBodies;
        const std::optional<float> mWater;
        const std::uint64_t mGeneration = Physics::allocateBodyGeneration();

        static Physics::Point point(const Misc::Vec3f& p) { return { p.x(), p.y(), p.z() }; }
        static Misc::Vec3f vec(Physics::Point p) { return { p.mX, p.mY, p.mZ }; }

        bool accepts(const Placement& self, std::uint32_t id, int mask) const
        {
            if (id == sTerrain)
                return (mask & CollisionType_HeightMap) != 0;
            const auto& other = mBodies.at(id);
            return (other.mGroup & mask) && (other.mMask & self.mGroup);
        }

        const Placement& get(const Owner& owner) const { return mBodies.at(mIndex.at(&owner)); }

    public:
        explicit WorkerQueries(Registry& registry, std::optional<float> water)
            : mWorld(registry.world())
            , mIndex(registry.mIndex)
            , mBodies(registry.mPlacements)
            , mWater(water)
        {
            for (auto& [id, entry] : registry.mPlacements)
                if (entry.mGroup & (CollisionType_Actor | CollisionType_Projectile))
                    entry.mRefresh = true;
        }

        void publish(const Owner& owner, const Physics::Transform& pose)
        {
            auto& entry = mBodies.at(mIndex.at(&owner));
            if (entry.mPose.mPosition != pose.mPosition || !std::ranges::equal(entry.mPose.mRotation, pose.mRotation))
            {
                mWorld.setTransform(entry.mBody, pose);
                entry.mPose = pose;
            }
        }

        const Owner* owner(Physics::BodyHandle handle) const
        {
            if (!handle)
                return nullptr;
            if (handle.mGeneration != mGeneration)
                throw std::logic_error("Standing identity outside the current batch");
            return handle.mIndex >= sWater ? nullptr : mBodies.at(handle.mIndex).mOwner;
        }

        std::optional<Physics::Hit> groundRay(Physics::Point from, Physics::Point to) const
        {
            return mWorld.cast({ from, to }, nullptr, Physics::Layer::World | Physics::Layer::Terrain);
        }

        std::uint32_t placement(const Owner& owner) const { return mIndex.at(&owner); }

        struct Impact
        {
            const Owner* mOwner;
            std::uint32_t mPlacement;
            int mGroup;
            Misc::Vec3f mPoint;
            Misc::Vec3f mNormal;
        };

        std::optional<Impact> projectile(
            const Owner& source, const Owner* caster, const Misc::Vec3f& from, const Misc::Vec3f& to) const
        {
            return projectileIf(source, [caster](const Owner& owner) { return &owner != caster; }, from, to);
        }

        template <class Accept>
        std::optional<Impact> projectileIf(
            const Owner& source, Accept accept, const Misc::Vec3f& from, const Misc::Vec3f& to) const
        {
            if (from == to)
                return {};
            const auto& self = get(source);
            const Physics::BodyFilter filter = [&](std::uint32_t id) {
                if (!accepts(self, id, self.mMask))
                    return false;
                if (id == sTerrain)
                    return true;
                const auto* other = mBodies.at(id).mOwner;
                return other != &source && accept(*other);
            };
            const Physics::Query query{ point(from), point(to), self.mExtents.mX, 0, false, false, &filter };
            const auto hit = mWorld.cast(query);
            if (mWater && (self.mMask & CollisionType_Water))
            {
                const auto water = Registry::waterHit(query, *mWater);
                if (water && (!hit || water->mFraction < hit->mFraction))
                    return Impact{ nullptr, sWater, CollisionType_Water, vec(water->mPosition), vec(water->mNormal) };
            }
            if (!hit)
                return {};
            const auto id = hit->mBodyId.value();
            const auto* other = id == sTerrain ? nullptr : &mBodies.at(id);
            return Impact{ other ? other->mOwner : nullptr, id, other ? other->mGroup : CollisionType_HeightMap,
                vec(hit->mPosition), vec(hit->mNormal) };
        }

        template <class Emit>
        void penetration(const Owner& actor, const Misc::Vec3f& center, Emit emit) const
        {
            const auto& self = get(actor);
            const int mask = self.mMask & ~(CollisionType_Actor | CollisionType_Projectile);
            const auto filter = [&](std::uint32_t id) { return accepts(self, id, mask); };
            for (const auto& contact : mWorld.bodyContacts(self.mBody, filter, point(center)))
                emit(-vec(contact.mNormal), contact.mDepth);
            if (mWater && (mask & CollisionType_Water))
            {
                const float depth = *mWater + self.mExtents.mZ - center.z();
                if (depth >= 0)
                    emit(Misc::Vec3f(0, 0, 1), depth);
            }
        }

        template <class Notify>
        Physics::CharacterHit trace(const Owner& actor, const Misc::Vec3f& from, const Misc::Vec3f& to, bool shortTrace,
            bool ignoreActors, const Notify& notify) const
        {
            const auto& self = get(actor);
            const auto motion = to - from;
            if (shortTrace && motion.length2() > 2 * 2.1f * 2.1f)
            {
                const auto ratio = 2.1f / motion.length();
                auto hit = trace(actor, from, from + motion * ratio, false, ignoreActors, notify);
                if (hit.mFraction < 1)
                {
                    hit.mFraction *= ratio;
                    hit.mEndPos = from + motion * hit.mFraction;
                    return hit;
                }
            }

            const int mask = ignoreActors ? self.mMask & ~CollisionType_Actor : self.mMask;
            const auto filter = [&](std::uint32_t id) { return accepts(self, id, mask); };
            Physics::CharacterHit best{ to, { 0, 0, 1 }, to };
            if (mWater && (mask & CollisionType_Water) && motion.z() < 0)
            {
                const float t = std::max(0.f, (*mWater + self.mExtents.mZ - from.z()) / motion.z());
                if (t < 1)
                {
                    const auto center = from + motion * t;
                    best = { center, { 0, 0, 1 }, { center.x(), center.y(), *mWater }, t,
                        false, true, { sWater, mGeneration } };
                }
            }

            for (const auto& hit : mWorld.sweepBody(self.mBody, point(from), point(to), filter))
            {
                const auto id = hit.mBodyId.value();
                const auto* other = id == sTerrain ? nullptr : &mBodies.at(id);
                const bool isActor = other && other->mGroup == CollisionType_Actor;
                float t = hit.mFraction;
                auto n = vec(hit.mNormal);
                if (isActor)
                {
                    const auto pair = [id](std::uint32_t candidate) { return id == candidate; };
                    if (!mWorld.bodyContacts(self.mBody, pair).empty())
                    {
                        n = vec(self.mPose.mPosition) - vec(other->mPose.mPosition);
                        n.z() = 0;
                        n.normalize();
                        t = 0;
                    }
                }
                if (t >= best.mFraction)
                    continue;
                if (other && other->mGroup == CollisionType_Projectile)
                {
                    notify(*other->mOwner, vec(hit.mPosition), n);
                    continue;
                }
                // ActorConvexCallback uses the reverse motion and accepts a strictly positive dot.
                if (motion * n >= 0)
                    continue;
                best = { from + motion * t, n, vec(hit.mPosition), t, isActor, false, { id, mGeneration } };
            }
            return best;
        }
    };
}

#endif
