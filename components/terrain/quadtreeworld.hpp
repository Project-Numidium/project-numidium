#ifndef COMPONENTS_TERRAIN_QUADTREEWORLD_H
#define COMPONENTS_TERRAIN_QUADTREEWORLD_H

#include "world.hpp"
#include <components/misc/vector.hpp>

#include <atomic>
#include <glm/vec4.hpp>
#include <map>
#include <memory>
#include <mutex>

#include <components/esm/refid.hpp>
#include <components/esm3/refnum.hpp>

namespace SceneUtil
{
    class Placement;
}

namespace Terrain
{
    class QuadTreeNode;
    class ViewDataMap;
    class ViewData;
    struct ViewDataEntry;
    class LandCache;

    struct ObjectPage
    {
        std::shared_ptr<SceneUtil::Placement> mRoot;
        // Active references include disabled objects. Only visible placements are pickable.
        std::vector<ESM::RefNum> mReferences;
        std::vector<std::pair<ESM::RefNum, std::shared_ptr<SceneUtil::Placement>>> mPickable;
    };
    using ObjectPagePtr = std::shared_ptr<const ObjectPage>;

    struct Land
    {
        std::shared_ptr<SceneUtil::Placement> mRoot;
        std::vector<glm::u8vec4> mColors;
    };

    struct Page
    {
        Misc::Vec2f mCenter;
        float mSize;
        std::shared_ptr<const Land> mLand;
        std::vector<ObjectPagePtr> mObjects;
    };

    struct ViewKey
    {
    };
    struct PageView
    {
        std::shared_ptr<ViewKey> mViewKey = std::make_shared<ViewKey>();
        std::vector<std::shared_ptr<const Page>> mPages;
    };

    /// @brief Terrain implementation that loads cells into a Quad Tree, with geometry LOD and texture LOD.
    class QuadTreeWorld : public World
    {
    public:
        QuadTreeWorld(Resource::ResourceSystem* resourceSystem, Storage* storage, float lodFactor, int vertexLodMod,
            bool debugChunks, ESM::RefId worldspace, double expiryDelay);
        bool debugChunks() const { return mDebugChunks; }

        ~QuadTreeWorld();

        bool enabled() const { return mEnabled; }
        void clearAssociatedCaches() override;
        void loadCell(int x, int y) override;
        void unloadCell(int x, int y) override;
        void enable(bool enabled) override;

        /// Zero restricts traversal to the active grid, including when the camera is outside it.
        void setViewDistance(float distance) override;

        std::unique_ptr<View> createView() override;
        void preload(View* view, const Misc::Vec3f& eyePoint, const Misc::Vec4i& cellgrid, std::atomic<bool>& abort,
            Loading::Reporter& reporter) override;
        void rebuildViews() override;


        class ChunkManager
        {
        public:
            virtual ~ChunkManager() = default;
            ChunkManager() = default;
            ChunkManager(ESM::RefId worldspace)
                : ChunkManager()
            {
                mWorldspace = worldspace;
            }
            virtual ObjectPagePtr getChunk(float size, const Misc::Vec2f& center, unsigned char lod,
                unsigned int lodFlags, bool activeGrid, const Misc::Vec3f& viewPoint)
                = 0;

            void setViewDistance(float viewDistance) { mViewDistance = viewDistance; }
            float getViewDistance() const { return mViewDistance; }

            // Automatically set by addChunkManager based on getViewDistance()
            unsigned int getMaxLodLevel() const { return mMaxLodLevel; }
            void setMaxLodLevel(unsigned int level) { mMaxLodLevel = level; }

        protected:
            ESM::RefId mWorldspace = ESM::RefId();

        private:
            float mViewDistance = 0.f;
            unsigned int mMaxLodLevel = ~0u;
        };
        void addChunkManager(ChunkManager*);

        void selectPages(PageView& pages, const Misc::Vec3f& eye, double referenceTime);

    private:
        void ensureQuadTreeBuilt();
        void loadPage(ViewDataEntry& entry, ViewData* vd, const Misc::Vec4i& gridbounds);

        std::unique_ptr<QuadTreeNode> mRootNode;
        std::unique_ptr<LandCache> mLand;
        std::map<std::pair<int, int>, std::shared_ptr<const Page>> mDefaultPages;
        bool mEnabled = false;
        bool mDebugChunks;

        std::unique_ptr<ViewDataMap> mViewDataMap;

        std::vector<ChunkManager*> mChunkManagers;

        std::mutex mQuadTreeMutex;
        bool mQuadTreeBuilt;
        float mLodFactor;
        int mVertexLodMod;
        std::atomic<float> mViewDistance;
        float mMinSize;
    };

}

#endif
