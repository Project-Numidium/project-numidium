#include "collisiondebugdraw.hpp"
#include <components/misc/bounds.hpp>

#include <algorithm>

namespace MWRender
{
    DebugDrawer::DebugDrawer(std::shared_ptr<Render::DebugOverlay> overlay)
        : mOverlay(std::move(overlay))
    {
    }

    DebugDrawer::~DebugDrawer()
    {
        setDebugMode(false);
    }

    void DebugDrawer::setDebugMode(bool enabled)
    {
        if (enabled && !mBatch)
        {
            mBatch = std::make_shared<Render::DebugGeometry>();
            mOverlay->insert(mBatch);
        }
        else if (!enabled && mBatch)
        {
            mOverlay->erase(mBatch);
            mBatch.reset();
            mCollisionViews.clear();
        }
    }

    void DebugDrawer::draw(const Physics::WorldQueries& world, std::optional<float> water)
    {
        if (!mBatch)
            return;
        mBatch->mLines.clear();
        Misc::Boundsf bounds;
        world.debugTriangles([&](Physics::Point a, Physics::Point b, Physics::Point c) {
            for (const auto& p : { a, b, c })
                bounds.expandBy(Misc::Vec3f(p.mX, p.mY, p.mZ));
            for (const auto& p : { a, b, b, c, c, a })
                mBatch->mLines.push_back({ { p.mX, p.mY, p.mZ } });
        });
        if (water && bounds.valid())
            for (unsigned i : { 0, 1, 1, 3, 3, 2, 2, 0 })
            {
                const auto corner = bounds.corner(i);
                mBatch->mLines.push_back({ { corner.x(), corner.y(), *water }, { 0, .5f, 1, 1 } });
            }
        showCollisions();
    }

    void DebugDrawer::showCollisions()
    {
        const auto now = std::chrono::steady_clock::now();
        for (auto& [from, to, created] : mCollisionViews)
        {
            if (now - created < std::chrono::seconds(2))
            {
                for (const auto& v : { from, to })
                    mBatch->mLines.push_back({ { v.x(), v.y(), v.z() }, { 1, 0, 0, 1 } });
            }
        }
        mCollisionViews.erase(
            std::remove_if(mCollisionViews.begin(), mCollisionViews.end(),
                [&now](const CollisionView& view) { return now - view.mCreated >= std::chrono::seconds(2); }),
            mCollisionViews.end());
    }

}
