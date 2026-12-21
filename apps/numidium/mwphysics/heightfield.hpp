#ifndef NUMIDIUM_MWPHYSICS_HEIGHTFIELD_H
#define NUMIDIUM_MWPHYSICS_HEIGHTFIELD_H


#include <memory>
#include <vector>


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


    private:
        std::shared_ptr<const ESMTerrain::LandObject> mHoldObject;

        void operator=(const HeightField&);
        HeightField(const HeightField&);
    };
}

#endif
