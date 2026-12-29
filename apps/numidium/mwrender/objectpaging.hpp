#ifndef NUMIDIUM_MWRENDER_OBJECTPAGING_H
#define NUMIDIUM_MWRENDER_OBJECTPAGING_H

#include <components/esm3/refnum.hpp>
#include <components/misc/vector.hpp>
#include <components/resource/resourcemanager.hpp>
#include <components/terrain/quadtreeworld.hpp>

#include <mutex>

namespace Resource
{
    class SceneManager;
}

namespace MWRender
{

    typedef std::tuple<Misc::Vec2f, float, bool> ChunkId; // Center, Size, ActiveGrid

    class ObjectPaging : public Resource::GenericResourceManager<ChunkId, Terrain::ObjectPagePtr>,
                         public Terrain::QuadTreeWorld::ChunkManager
    {
    public:
        ObjectPaging(Resource::SceneManager* sceneManager, ESM::RefId worldspace);
        // Call between terrain traversals, with preloading stopped. Keeps reference overrides intact.
        void configure(bool enabled, bool activeGrid, float minSize);
        ~ObjectPaging() = default;

        Terrain::ObjectPagePtr getChunk(float size, const Misc::Vec2f& center, unsigned char lod, unsigned int lodFlags,
            bool activeGrid, const Misc::Vec3f& viewPoint) override;

        Terrain::ObjectPagePtr createChunk(
            float size, const Misc::Vec2f& center, bool activeGrid, const Misc::Vec3f& viewPoint, unsigned char lod);

        /// @return true if view needs rebuild
        bool enableObject(int type, ESM::RefNum refnum, const Misc::Vec3f& pos, const Misc::Vec2i& cell, bool enabled);

        /// @return true if view needs rebuild
        bool blacklistObject(int type, ESM::RefNum refnum, const Misc::Vec3f& pos, const Misc::Vec2i& cell);

        void clear();

        /// Must be called after clear() before rendering starts.
        /// @return true if view needs rebuild
        bool unlockCache();

        void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const override;

        void getPagedRefnums(const Misc::Vec4i& activeGrid, std::vector<ESM::RefNum>& out);

    private:
        Resource::SceneManager* mSceneManager;
        bool mEnabled = false;
        bool mActiveGrid = false;
        float mMinSize = 0.f;
        float mMinSizeMergeFactor;

        std::mutex mRefTrackerMutex;
        struct RefTracker
        {
            std::set<ESM::RefNum> mDisabled;
            std::set<ESM::RefNum> mBlacklist;
            bool operator==(const RefTracker& other) const
            {
                return mDisabled == other.mDisabled && mBlacklist == other.mBlacklist;
            }
        };
        RefTracker mRefTracker;
        RefTracker mRefTrackerNew;
        bool mRefTrackerLocked;

        const RefTracker& getRefTracker() const { return mRefTracker; }
        RefTracker& getWritableRefTracker() { return mRefTrackerLocked ? mRefTrackerNew : mRefTracker; }

        std::mutex mSizeCacheMutex;
        typedef std::map<ESM::RefNum, float> SizeCache;
        SizeCache mSizeCache;

        std::mutex mLODNameCacheMutex;
        typedef std::pair<std::string, unsigned char> LODNameCacheKey; // Key: mesh name, lod level
        using LODNameCache = std::map<LODNameCacheKey, VFS::Path::Normalized>; // Cache: key, mesh name to use
        LODNameCache mLODNameCache;
    };

}

#endif
