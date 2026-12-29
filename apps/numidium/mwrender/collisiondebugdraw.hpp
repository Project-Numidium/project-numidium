#ifndef NUMIDIUM_MWRENDER_COLLISIONDEBUGDRAW_H
#define NUMIDIUM_MWRENDER_COLLISIONDEBUGDRAW_H

#include <chrono>
#include <components/misc/vector.hpp>
#include <vector>

#include <components/physics/worldqueries.hpp>
#include <components/render/debuggeometry.hpp>
#include <optional>

namespace MWRender
{

    class DebugDrawer
    {
    private:
        struct CollisionView
        {
            Misc::Vec3f mOrig;
            Misc::Vec3f mEnd;
            std::chrono::time_point<std::chrono::steady_clock> mCreated;
            CollisionView(Misc::Vec3f orig, Misc::Vec3f normal)
                : mOrig(orig)
                , mEnd(orig + normal * 20)
                , mCreated(std::chrono::steady_clock::now())
            {
            }
        };
        std::vector<CollisionView> mCollisionViews;

        std::shared_ptr<Render::DebugOverlay> mOverlay;
        std::shared_ptr<Render::DebugGeometry> mBatch;
        void showCollisions();

    public:
        explicit DebugDrawer(std::shared_ptr<Render::DebugOverlay> overlay);
        ~DebugDrawer();
        void setDebugMode(bool enabled);
        void draw(const Physics::WorldQueries& world, std::optional<float> water);
        void contact(Misc::Vec3f point, Misc::Vec3f normal) { mCollisionViews.emplace_back(point, normal); }
    };
}
#endif
