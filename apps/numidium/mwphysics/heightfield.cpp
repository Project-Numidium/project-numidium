#include "heightfield.hpp"
#include <utility>

namespace MWPhysics
{
    HeightField::HeightField(const float* heights, int x, int y, int size, int verts, float minH, float maxH,
        std::shared_ptr<const ESMTerrain::LandObject> holdObject, PhysicsTaskScheduler* scheduler)
        : mHoldObject(std::move(holdObject))
    {
    }

    HeightField::~HeightField() = default;
}
