#include "runtime.hpp"

#include "scene.hpp"

#include <components/debug/debuglog.hpp>
#include <components/physics/staticqueries.hpp>

#include <iostream>
#include <stdexcept>

namespace Physics::Jolt
{
    namespace
    {
        class Provider final : public StaticQueries
        {
            Scene mScene;
            const char* mOwner;
            mutable bool mReportedCast = false;
            mutable bool mReportedHit = false;
            mutable bool mReportedCylinder = false;
            bool mReportedFull = false;
            std::size_t mBodies = 0;

        public:
            explicit Provider(const char* owner)
                : mOwner(owner)
            {
            }

            BodyHandle add(std::uint32_t placement, const Resource::CollisionShape& shape,
                const Transform& transform, float scale) override
            {
                if (mBodies >= Scene::sCapacity)
                {
                    if (!mReportedFull)
                        Log(Debug::Warning) << "Jolt " << mOwner << " at capacity, keeping overflow bodies on Bullet";
                    mReportedFull = true;
                    return {};
                }
                try
                {
                    auto handle = mScene.add(placement, shape, transform, Layer::World, scale);
                    ++mBodies;
                    return handle;
                }
                catch (const std::invalid_argument& e)
                {
                    Log(Debug::Warning) << "Jolt " << mOwner << " keeping " << shape.mFileName
                                        << " on Bullet: " << e.what();
                    return {};
                }
            }

            void remove(BodyHandle handle) override
            {
                mScene.remove(handle);
                --mBodies;
            }

            std::optional<Hit> cast(const Query& query) const override
            {
                auto hit = mScene.cast(query);
                if (!mReportedCast || (hit && !mReportedHit) || (query.mCylinder && hit && !mReportedCylinder))
                {
                    Log(Debug::Info) << "Jolt " << mOwner << " static queries bodies=" << mBodies
                                     << " cylinder=" << query.mCylinder << " hit=" << bool(hit);
                    mReportedCast = true;
                    mReportedHit |= bool(hit);
                    mReportedCylinder |= query.mCylinder && bool(hit);
                }
                return hit;
            }
        };
    }

    void enableStaticQueries()
    {
        StaticQueries::sCreate = [](const char* owner) -> std::unique_ptr<StaticQueries> {
            return std::make_unique<Provider>(owner);
        };
        std::clog << "Experimental Jolt static queries enabled. Bullet retains terrain and mutable collision.\n";
    }
}
