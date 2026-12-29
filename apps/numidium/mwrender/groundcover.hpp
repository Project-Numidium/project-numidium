#ifndef NUMIDIUM_MWRENDER_GROUNDCOVER_H
#define NUMIDIUM_MWRENDER_GROUNDCOVER_H

#include <components/esm3/loadcell.hpp>
#include <components/misc/vector.hpp>
#include <components/resource/resourcemanager.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/terrain/quadtreeworld.hpp>
#include <components/vfs/pathutil.hpp>

namespace MWWorld
{
    class ESMStore;
    class GroundcoverStore;
}

namespace MWRender
{
    typedef std::tuple<Misc::Vec2f, float> GroundcoverChunkId; // Center, Size
    class Groundcover : public Resource::GenericResourceManager<GroundcoverChunkId, Terrain::ObjectPagePtr>,
                        public Terrain::QuadTreeWorld::ChunkManager
    {
    public:
        Groundcover(Resource::SceneManager* sceneManager, float density, float viewDistance,
            const MWWorld::GroundcoverStore& store);
        ~Groundcover();

        Terrain::ObjectPagePtr getChunk(float size, const Misc::Vec2f& center, unsigned char lod, unsigned int lodFlags,
            bool activeGrid, const Misc::Vec3f& viewPoint) override;

        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

        struct GroundcoverEntry
        {
            ESM::Position mPos;
            float mScale;

            GroundcoverEntry(const ESM::CellRef& ref)
                : mPos(ref.mPos)
                , mScale(ref.mScale)
            {
            }
        };

    private:
        using InstanceMap = std::map<VFS::Path::Normalized, std::vector<GroundcoverEntry>, std::less<>>;

        Resource::SceneManager* mSceneManager;
        float mDensity;
        const MWWorld::GroundcoverStore& mGroundcoverStore;

        Terrain::ObjectPagePtr createChunk(InstanceMap& instances, const Misc::Vec2f& center);
        void collectInstances(InstanceMap& instances, float size, const Misc::Vec2f& center);
    };
}

#endif
