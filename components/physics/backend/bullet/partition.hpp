#ifndef NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_BULLET_PARTITION_HPP
#define NUMIDIUM_COMPONENTS_PHYSICS_BACKEND_BULLET_PARTITION_HPP

#include <components/physics/cast.hpp>
#include <components/physics/staticqueries.hpp>

#include <mutex>
#include <unordered_map>

namespace Physics::Bullet
{
    // Keep the original world complete for interaction queries, animation and changes of ownership.
    // Only immutable placements are excluded from the native physical sweep.
    class Partition
    {
        std::unique_ptr<StaticQueries> mQueries;
        std::unordered_map<const btCollisionObject*, BodyHandle> mHandles;
        mutable std::mutex mMutex;

    public:
        explicit Partition(const char* owner)
            : mQueries(StaticQueries::sCreate(owner))
        {
        }

        static std::unique_ptr<Partition> create(const char* owner)
        {
            return StaticQueries::sCreate ? std::make_unique<Partition>(owner) : nullptr;
        }

        void add(const btCollisionObject& object, const Resource::CollisionShape& shape,
            const Transform& transform, float scale)
        {
            if (!shape.hasCollision() || !shape.mAnimatedShapes.empty()
                || shape.mVisualCollisionType != Resource::VisualCollisionType::None
                || (shape.mRoot && std::holds_alternative<Resource::Heightfield>(*shape.mRoot)))
                return;
            std::lock_guard lock(mMutex);
            if (mHandles.contains(&object))
                return;
            if (auto handle = mQueries->add(static_cast<std::uint32_t>(object.getUserIndex()), shape, transform, scale))
                mHandles.emplace(&object, handle);
        }

        void remove(const btCollisionObject& object)
        {
            std::lock_guard lock(mMutex);
            if (const auto it = mHandles.find(&object); it != mHandles.end())
            {
                mQueries->remove(it->second);
                mHandles.erase(it);
            }
        }

        template <class World>
        std::optional<Hit> cast(World& world, const Query& query, int mask) const
        {
            std::lock_guard lock(mMutex);
            if (query.mVisual || mHandles.empty())
                return Physics::cast(world, query, mask);
            const CollisionFilter native = [&](const btCollisionObject& body) { return !mHandles.contains(&body); };
            auto hit = Physics::cast(world, query, mask, &native);
            auto other = mQueries->cast(query);
            if (!other || (hit && hit->mFraction < other->mFraction))
                return hit;
            // Defer mixed exact ties to the unchanged world until contact policy is settled.
            if (hit && hit->mFraction == other->mFraction)
                return Physics::cast(world, query, mask);
            other->mBody = {};
            return other;
        }
    };
}
#endif
