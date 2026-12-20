#ifndef NUMIDIUM_MWRENDER_COLLISIONDEBUGDRAW_H
#define NUMIDIUM_MWRENDER_COLLISIONDEBUGDRAW_H

#include <chrono>
#include <vector>

#include <osg/Array>
#include <osg/PrimitiveSet>
#include <osg/ref_ptr>

#include <optional>
#include <components/physics/worldqueries.hpp>
namespace osg
{
    class Group;
    class Geometry;
}

namespace MWRender
{

    class DebugDrawer
    {
    private:
        struct CollisionView
        {
            osg::Vec3f mOrig;
            osg::Vec3f mEnd;
            std::chrono::time_point<std::chrono::steady_clock> mCreated;
            CollisionView(osg::Vec3f orig, osg::Vec3f normal)
                : mOrig(orig)
                , mEnd(orig + normal * 20)
                , mCreated(std::chrono::steady_clock::now())
            {
            }
        };
        std::vector<CollisionView> mCollisionViews;

        osg::ref_ptr<osg::Group> mParentNode;
        osg::ref_ptr<osg::Geometry> mLinesGeometry;
        osg::ref_ptr<osg::Geometry> mTrisGeometry;
        osg::ref_ptr<osg::Vec3Array> mLinesVertices;
        osg::ref_ptr<osg::Vec3Array> mTrisVertices;
        osg::ref_ptr<osg::Vec4Array> mLinesColors;
        osg::ref_ptr<osg::DrawArrays> mLinesDrawArrays;
        osg::ref_ptr<osg::DrawArrays> mTrisDrawArrays;
        bool mDebugOn = false;
        void createGeometry();
        void destroyGeometry();
        void showCollisions();

    public:
        explicit DebugDrawer(osg::ref_ptr<osg::Group> parentNode);
        ~DebugDrawer();
        void setDebugMode(bool enabled);
        void draw(const Physics::WorldQueries& world, std::optional<float> water);
        void contact(osg::Vec3f point, osg::Vec3f normal) { mCollisionViews.emplace_back(point, normal); }
    };
}
#endif
