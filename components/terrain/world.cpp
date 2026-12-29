#include "world.hpp"
#include <components/misc/vector.hpp>

#include "storage.hpp"

namespace Terrain
{
    World::World(Resource::ResourceSystem* resources, Storage* storage, ESM::RefId worldspace)
        : mStorage(storage)
        , mResourceSystem(resources)
        , mBorderVisible(false)
        , mWorldspace(worldspace)
    {
    }

    void World::loadCell(int x, int y)
    {
        mLoadedCells.emplace(x, y);
    }

    void World::unloadCell(int x, int y)
    {
        mLoadedCells.erase({ x, y });
    }

    float World::getHeightAt(const Misc::Vec3f& worldPos)
    {
        return mStorage->getHeightAt(worldPos, mWorldspace);
    }
}
