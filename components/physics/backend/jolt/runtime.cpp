#include "runtime.hpp"

#include "scene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/physics/worldqueries.hpp>

#include <iostream>
#include <limits>
#include <mutex>

namespace Physics::Jolt
{
    namespace
    {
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

            std::array<BodyHandle, 2> addClientTerrain(
                const Resource::Heightfield& field, const Transform& transform) override
            {
                // Diamond subdivision uses opposite diagonals in the SDK's ray traversal.
                auto mesh = std::make_shared<TriangleMesh>(field.triangulate());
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
                Resource::CollisionShape rays;
                rays.mRoot = std::move(mesh);
                Resource::CollisionShape hulls;
                hulls.mRoot = field;
                constexpr auto id = std::numeric_limits<std::uint32_t>::max();
                std::lock_guard lock(mMutex);
                const auto first = mScene.add(id, hulls, transform, Layer::Terrain, 1, Scene::Usage::Hulls);
                try
                {
                    const auto second = mScene.add(id, rays, transform, Layer::Terrain, 1, Scene::Usage::Rays);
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
                auto hit = mScene.cast(query, { mask }, box);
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

    void enableWorldQueries()
    {
        WorldQueries::sCreate = createWorldQueries;
        std::clog << "Experimental Jolt world queries enabled.\n";
    }
}
