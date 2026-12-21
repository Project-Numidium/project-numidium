#ifndef NUMIDIUM_MWPHYSICS_CLIENTQUERIES_HPP
#define NUMIDIUM_MWPHYSICS_CLIENTQUERIES_HPP

#include "collisiontype.hpp"

#include <components/physics/worldqueries.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>

namespace MWPhysics
{
    // One game-thread registration per live owner. A shape rebuild changes its native
    // handle but not its placement. Only the owner resolves the current game reference.
    template <class Owner>
    class ClientQueries
    {
        template <class>
        friend class WorkerQueries;
        static constexpr auto sAnonymous = std::numeric_limits<std::uint32_t>::max();

        struct Placement
        {
            const Owner* mOwner;
            int mGroup;
            int mMask;
            Physics::BodyHandle mBody;
            Physics::Transform mPose;
            Physics::Point mExtents;
            bool mRefresh = false;
        };

        std::unique_ptr<Physics::WorldQueries> mWorld;
        std::map<const Owner*, std::uint32_t> mIndex;
        std::map<std::uint32_t, Placement> mPlacements;
        std::uint32_t mNext = 0;
        std::function<void()> mJoin;

        void join() const
        {
            if (mJoin)
                mJoin();
        }

        static Physics::Layer layer(int group)
        {
            switch (group)
            {
                case CollisionType_Actor: return Physics::Layer::Actor;
                case CollisionType_Projectile: return Physics::Layer::Projectile;
                case CollisionType_Door: return Physics::Layer::Door;
                case CollisionType_CameraOnly: return Physics::Layer::Camera;
                case CollisionType_VisualOnly: return Physics::Layer::Interaction;
                case CollisionType_World: return Physics::Layer::World;
                default: throw std::invalid_argument("Unknown client collision group");
            }
        }

        // Water is an infinite horizontal half-space. Rays cross either way, but a sphere
        // can leave the half-space freely and hits at zero when moving deeper inside.
        static std::optional<Physics::Hit> waterHit(const Physics::Query& query, float level)
        {
            const auto& a = query.mFrom;
            const auto& b = query.mTo;
            const float dz = b.mZ - a.mZ;
            if (dz == 0 || (query.mRadius > 0 ? dz > 0 : a.mZ == level))
                return {};
            float t = (level + query.mRadius - a.mZ) / dz;
            if (query.mRadius > 0)
                t = std::max(0.f, t);
            if (t < 0 || t >= 1)
                return {};
            return Physics::Hit{ { std::lerp(a.mX, b.mX, t), std::lerp(a.mY, b.mY, t), level },
                { 0, 0, dz < 0 ? 1.f : -1.f }, t };
        }

    public:
        explicit ClientQueries(std::unique_ptr<Physics::WorldQueries> provider, std::function<void()> join = {})
            : mWorld(std::move(provider))
            , mJoin(std::move(join))
        {
            if (!mWorld)
                throw std::invalid_argument("Missing client query provider");
        }

        Physics::WorldQueries& world() { return *mWorld; }

        const Owner* resolve(std::uint32_t placement) const
        {
            const auto found = mPlacements.find(placement);
            return found == mPlacements.end() ? nullptr : found->second.mOwner;
        }

        std::uint32_t add(const Owner& owner, int group, int mask, const Resource::CollisionShape& shape,
            const Physics::Transform& pose, float scale = 1, Physics::Point extents = {})
        {
            join();
            if (mNext >= sAnonymous - 1)
                throw std::overflow_error("Client placement IDs exhausted");
            if (mIndex.contains(&owner))
                throw std::logic_error("Duplicate client placement");
            const auto id = mNext++;
            const auto body = mWorld->add(id, shape, pose, scale, layer(group));
            mPlacements.emplace(id, Placement{ &owner, group, mask, body, pose, extents });
            mIndex.emplace(&owner, id);
            return id;
        }

        void remove(const Owner& owner)
        {
            join();
            const auto it = mIndex.find(&owner);
            if (it == mIndex.end())
                return;
            mWorld->remove(mPlacements.at(it->second).mBody);
            mPlacements.erase(it->second);
            mIndex.erase(it);
        }

        void replace(const Owner& owner, const Resource::CollisionShape& shape, const Physics::Transform& pose, float scale)
        {
            join();
            const auto id = mIndex.at(&owner);
            auto& entry = mPlacements.at(id);
            const auto body = mWorld->add(id, shape, pose, scale, layer(entry.mGroup));
            mWorld->remove(entry.mBody);
            entry.mBody = body;
            entry.mPose = pose;
        }

        void move(const Owner& owner, const Physics::Transform& pose)
        {
            join();
            auto& entry = mPlacements.at(mIndex.at(&owner));
            if (entry.mRefresh || entry.mPose.mPosition != pose.mPosition
                || !std::ranges::equal(entry.mPose.mRotation, pose.mRotation))
            {
                mWorld->setTransform(entry.mBody, pose);
                entry.mRefresh = false;
                entry.mPose = pose;
            }
        }

        void sync(const Owner& owner, int group, int mask, const Physics::Transform& pose, Physics::Point half,
            bool cylinder = false)
        {
            join();
            const auto it = mIndex.find(&owner);
            if (it != mIndex.end())
            {
                auto& entry = mPlacements.at(it->second);
                entry.mMask = mask;
                if (entry.mExtents == half)
                {
                    move(owner, pose);
                    return;
                }
            }

            Resource::CollisionShape shape;
            if (group == CollisionType_Projectile)
                shape.mRoot = Physics::Sphere{ half.mX };
            else if (cylinder)
                shape.mRoot = Physics::Cylinder{ half.mX, 2 * half.mZ };
            else
                shape.mRoot = Physics::Box{ half };

            if (it == mIndex.end())
                add(owner, group, mask, shape, pose, 1, half);
            else
            {
                replace(owner, shape, pose, 1);
                mPlacements.at(it->second).mExtents = half;
            }
        }

        Physics::Bounds bounds(const Owner& owner) const
        {
            return mWorld->bounds(mPlacements.at(mIndex.at(&owner)).mBody);
        }

        template <class Emit>
        void contacts(const Owner& owner, int mask, int group, Emit emit) const
        {
            const auto body = mPlacements.at(mIndex.at(&owner)).mBody;
            const Physics::BodyFilter accept = [&](std::uint32_t id) {
                if (id == sAnonymous)
                    return false;
                const auto& entry = mPlacements.at(id);
                return (entry.mGroup & mask) && (entry.mMask & group);
            };
            for (const auto& contact : mWorld->bodyContacts(body, accept))
            {
                const auto* other = mPlacements.at(contact.mOther).mOwner;
                const auto n = contact.mNormal;
                // The existing door test uses the point and outward normal on the mesh
                // for triangle contacts, and on the actor for convex pairs.
                if (contact.mMeshSurface)
                    emit(*other, contact.mOnSelf, n);
                else
                    emit(*other, contact.mOnOther, Physics::Point{ -n.mX, -n.mY, -n.mZ });
            }
        }

        // Apply both halves of the collision mask and the caller's selection before
        // choosing a closest hit. An excluded actor must not clip the remaining ray.
        using Filter = std::function<bool(const Owner*, int)>;
        std::optional<Physics::Hit> cast(const Physics::Query& query, int mask, int group, const Filter& filter,
            const Owner*& owner, std::optional<float> water = {}) const
        {
            owner = nullptr;
            const auto accepts = [&](const Owner* candidate, int category, int respondsTo) {
                return (mask & category) && (group & respondsTo)
                    && (!query.mFilter || !*query.mFilter || (*query.mFilter)(sAnonymous))
                    && (!filter || filter(candidate, category));
            };
            const Physics::BodyFilter selected = [&](std::uint32_t id) {
                if (id == sAnonymous)
                    return accepts(nullptr, CollisionType_HeightMap, CollisionType_Actor | CollisionType_Projectile);
                const auto& entry = mPlacements.at(id);
                return accepts(entry.mOwner, entry.mGroup, entry.mMask);
            };
            auto probe = query;
            probe.mFilter = &selected;
            auto hit = mWorld->cast(probe);
            if (water && accepts(nullptr, CollisionType_Water, CollisionType_Actor | CollisionType_Projectile))
            {
                const auto surface = waterHit(query, *water);
                if (surface && (!hit || surface->mFraction < hit->mFraction))
                    return surface;
            }
            if (hit)
            {
                if (hit->mBodyId && *hit->mBodyId != sAnonymous)
                    owner = mPlacements.at(*hit->mBodyId).mOwner;
                hit->mBodyId.reset();
                hit->mBody = {};
            }
            return hit;
        }
    };
}

#endif
