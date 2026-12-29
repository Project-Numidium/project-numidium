#include "runtime.hpp"

#include "scene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/physics/worldqueries.hpp>

#include <atomic>
#include <chrono>
#include <iostream>
#include <limits>
#include <list>
#include <mutex>

namespace Physics::Jolt
{
    namespace
    {
        std::atomic<std::uint64_t> sCasts{ 0 };
        std::atomic<std::uint64_t> sCastTime{ 0 };

        struct TerrainCollision
        {
            Resource::Heightfield mSource;
            Resource::CollisionShape mHulls;
            Resource::CollisionShape mRays;
        };

        std::shared_ptr<const TerrainCollision> prepareTerrain(const Resource::Heightfield& field)
        {
            // Compare the samples as well as dimensions. A mod, editor change or another
            // world can reuse coordinates without sharing any height data.
            static std::mutex mutex;
            static std::list<std::shared_ptr<const TerrainCollision>> cache;
            {
                std::lock_guard lock(mutex);
                for (auto it = cache.begin(); it != cache.end(); ++it)
                {
                    const auto& source = (*it)->mSource;
                    if (source.mRows == field.mRows && source.mColumns == field.mColumns
                        && source.mSpacing == field.mSpacing && source.mAlternatingDiagonals == field.mAlternatingDiagonals
                        && source.mHeights == field.mHeights)
                    {
                        cache.splice(cache.begin(), cache, it);
                        return cache.front();
                    }
                }
            }
            auto entry = std::make_shared<TerrainCollision>();
            entry->mSource = field;
            // Diamond subdivision uses opposite diagonals in the SDK's ray traversal.
            auto hulls = std::make_shared<TriangleMesh>(field.triangulate());
            auto mesh = std::make_shared<TriangleMesh>(*hulls);
            for (std::uint32_t y = 0; y + 1 < field.mRows; ++y)
                for (std::uint32_t x = 0; x + 1 < field.mColumns; ++x)
                {
                    const auto a = x + y * field.mColumns;
                    const auto b = a + 1;
                    const auto c = b + field.mColumns;
                    const auto d = a + field.mColumns;
                    const auto i = 2 * (x + y * (field.mColumns - 1));
                    if ((x + y) % 2)
                    {
                        mesh->mTriangles[i] = { a, b, c };
                        mesh->mTriangles[i + 1] = { a, c, d };
                    }
                    else
                    {
                        mesh->mTriangles[i] = { a, b, d };
                        mesh->mTriangles[i + 1] = { b, c, d };
                    }
                }
            entry->mRays.mRoot = std::move(mesh);
            entry->mHulls.mRoot = std::move(hulls);
            WorldQueries::preload(entry->mHulls);
            WorldQueries::preload(entry->mRays);
            std::lock_guard lock(mutex);
            cache.push_front(entry);
            if (cache.size() > 32)
                cache.pop_back();
            return entry;
        }

        class Provider final : public WorldQueries
        {
            Scene mScene;
            const char* mOwner;
            mutable bool mReportedCast = false;
            mutable bool mReportedSweep = false;
            mutable bool mReportedHit = false;
            mutable bool mReportedCylinder = false;
            mutable std::mutex mMutex;
            std::size_t mBodies = 0;

        public:
            explicit Provider(const char* owner)
                : mOwner(owner)
            {
            }

            BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape,
                const Transform& transform, float scale, Layer layer) override
            {
                std::lock_guard lock(mMutex);
                const auto handle = mScene.add(placement, shape, transform, layer, scale);
                ++mBodies;
                return handle;
            }

            std::vector<BodyHandle> addAssembly(std::uint32_t placement, const Resource::CollisionShape& shape,
                const Transform& transform, float scale, bool settle, bool simulate) override
            {
                std::lock_guard lock(mMutex);
                auto parts = mScene.addAssembly(placement, shape, transform, scale, settle, simulate);
                mBodies += parts.size();
                return parts;
            }

            RigidState readBody(BodyHandle handle) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.readBody(handle);
            }

            void writeBody(BodyHandle handle, const RigidState& state) override
            {
                std::lock_guard lock(mMutex);
                mScene.writeBody(handle, state);
            }

            void simulate(float seconds, const DynamicsSettings& settings, std::span<const Pusher> actors) override
            {
                std::lock_guard lock(mMutex);
                mScene.simulate(seconds, settings, actors);
            }

            std::array<BodyHandle, 2> addClientTerrain(
                const Resource::Heightfield& field, const Transform& transform) override
            {
                const auto tile = prepareTerrain(field);
                constexpr auto id = std::numeric_limits<std::uint32_t>::max();
                std::lock_guard lock(mMutex);
                const auto first = mScene.add(id, tile->mHulls, transform, Layer::Terrain, 1, Scene::Usage::Hulls);
                try
                {
                    const auto second = mScene.add(id, tile->mRays, transform, Layer::Terrain, 1, Scene::Usage::Rays);
                    mBodies += 2;
                    return { first, second };
                }
                catch (...)
                {
                    mScene.remove(first);
                    throw;
                }
            }

            void setTransform(BodyHandle handle, const Transform& transform) override
            {
                std::lock_guard lock(mMutex);
                mScene.setTransform(handle, transform);
            }

            void setEnabled(BodyHandle handle, bool enabled) override
            {
                std::lock_guard lock(mMutex);
                mScene.setEnabled(handle, enabled);
            }

            void remove(BodyHandle handle) override
            {
                std::lock_guard lock(mMutex);
                mScene.remove(handle);
                --mBodies;
            }

            std::uint32_t placement(BodyHandle handle) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.placement(handle);
            }

            std::vector<std::uint32_t> candidates(Point from, Point to) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.candidates(from, to);
            }

            void debugTriangles(const DrawTriangle& emit) const override
            {
                std::lock_guard lock(mMutex);
                mScene.debugTriangles(emit);
            }

            Bounds bounds(BodyHandle handle) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.bounds(handle);
            }

            std::vector<Contact> contacts(Point center, const QueryShape& shape, const BodyFilter& filter) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.contacts(center, shape, filter);
            }

            bool overlaps(BodyHandle handle, const Transform& pose, const Occupant& actor) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.overlaps(handle, pose, actor);
            }

            std::vector<Hit> sweepBody(BodyHandle body, Point from, Point to, const BodyFilter& filter) const override
            {
                std::lock_guard lock(mMutex);
                auto results = mScene.sweepBody(body, from, to, filter);
                if (!mReportedSweep && !results.empty())
                {
                    Log(Debug::Info) << "Jolt " << mOwner << " oriented sweep candidates=" << results.size();
                    mReportedSweep = true;
                }
                return results;
            }

            std::vector<BodyContact> bodyContacts(
                BodyHandle body, const BodyFilter& filter, std::optional<Point> at) const override
            {
                std::lock_guard lock(mMutex);
                return mScene.bodyContacts(body, filter, at);
            }

            std::optional<Hit> cast(const Query& query, const Box* box, Layer mask) const override
            {
                std::lock_guard lock(mMutex);
                const auto start = std::chrono::steady_clock::now();
                auto hit = mScene.cast(query, { mask }, box);
                const auto elapsed = std::chrono::steady_clock::now() - start;
                sCastTime.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count(),
                    std::memory_order_relaxed);
                sCasts.fetch_add(1, std::memory_order_relaxed);
                if (!mReportedCast || (hit && !mReportedHit) || (query.mCylinder && hit && !mReportedCylinder))
                {
                    Log(Debug::Info) << "Jolt " << mOwner << " world queries bodies=" << mBodies
                                     << " cylinder=" << query.mCylinder << " hit=" << bool(hit);
                    mReportedCast = true;
                    mReportedHit |= bool(hit);
                    mReportedCylinder |= query.mCylinder && bool(hit);
                }
                return hit;
            }
        };
    }

    std::unique_ptr<WorldQueries> createWorldQueries(const char* owner)
    {
        return std::make_unique<Provider>(owner);
    }

    std::string queryProfile()
    {
        const auto count = sCasts.load(std::memory_order_relaxed);
        const auto nanos = sCastTime.load(std::memory_order_relaxed);
        return "Jolt world casts (process total) " + std::to_string(count) + "\nMean cast time (ns) "
            + std::to_string(count ? nanos / count : 0);
    }
}

void Physics::WorldQueries::preloadTerrain(const Resource::Heightfield& field)
{
    Jolt::prepareTerrain(field);
}

void Physics::WorldQueries::preload(const Resource::CollisionShape& shape)
{
    Jolt::shapeBounds(shape);
}

std::unique_ptr<Physics::WorldQueries> Physics::WorldQueries::create(const char* owner)
{
    return Jolt::createWorldQueries(owner);
}
