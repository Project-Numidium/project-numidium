#ifndef NUMIDIUM_MWPHYSICS_HEIGHTFIELD_H
#define NUMIDIUM_MWPHYSICS_HEIGHTFIELD_H

#ifndef NUMIDIUM_JOLT_ONLY
#include <LinearMath/btScalar.h>
#endif

#include <memory>
#include <vector>

#ifndef NUMIDIUM_JOLT_ONLY
class btCollisionObject;
class btHeightfieldTerrainShape;
#endif

namespace ESMTerrain
{
    class LandObject;
}

namespace MWPhysics
{
    class PhysicsTaskScheduler;

    class HeightField
    {
    public:
        HeightField(const float* heights, int x, int y, int size, int verts, float minH, float maxH,
            std::shared_ptr<const ESMTerrain::LandObject> holdObject, PhysicsTaskScheduler* scheduler);
        ~HeightField();

#ifndef NUMIDIUM_JOLT_ONLY
        btCollisionObject* getCollisionObject();
        const btCollisionObject* getCollisionObject() const;
        const btHeightfieldTerrainShape* getShape() const;
#endif

    private:
#ifndef NUMIDIUM_JOLT_ONLY
        std::unique_ptr<btHeightfieldTerrainShape> mShape;
        std::unique_ptr<btCollisionObject> mCollisionObject;
#endif
        std::shared_ptr<const ESMTerrain::LandObject> mHoldObject;
#ifndef NUMIDIUM_JOLT_ONLY
#if BT_BULLET_VERSION < 310
        std::vector<btScalar> mHeights;
#endif

        PhysicsTaskScheduler* mTaskScheduler;
#endif

        void operator=(const HeightField&);
        HeightField(const HeightField&);
    };
}

#endif
