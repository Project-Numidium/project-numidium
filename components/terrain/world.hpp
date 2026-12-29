#ifndef COMPONENTS_TERRAIN_WORLD_H
#define COMPONENTS_TERRAIN_WORLD_H

#include <components/misc/framestats.hpp>

#include <osg/Vec3f>
#include <osg/Vec4i>

#include <atomic>
#include <memory>
#include <set>

#include <components/esm/refid.hpp>

#include "view.hpp"

namespace Resource
{
    class ResourceSystem;
}

namespace Loading
{
    class Reporter;
}

namespace Terrain
{
    class Storage;

    /**
     * @brief The basic interface for a terrain world. How the terrain chunks are paged and displayed
     *  is up to the implementation.
     */
    class World
    {
    public:
        World(Resource::ResourceSystem* resources, Storage* storage, ESM::RefId worldspace);
        virtual ~World() = default;

        /// Apply the scene manager's texture filtering settings to all cached textures.
        /// @note Thread safe.
        virtual void updateTextureFiltering() {}

        float getHeightAt(const osg::Vec3f& worldPos);

        /// Clears the cached land and landtexture data.
        /// @note Thread safe.
        virtual void clearAssociatedCaches() {}

        /// Load a terrain cell and store it in the View for later use.
        /// @note Thread safe.
        virtual void cacheCell(View* view, int x, int y) {}

        /// Track an active cell.
        /// @note Not thread safe.
        virtual void loadCell(int x, int y);

        /// Release an active cell.
        /// @note Not thread safe.
        virtual void unloadCell(int x, int y);

        virtual void enable(bool enabled) {}

        virtual void setBordersVisible(bool visible) { mBorderVisible = visible; }
        virtual bool getBordersVisible() { return mBorderVisible; }

        /// Create a View to use with preload feature.
        /// @note Thread safe.
        virtual std::unique_ptr<View> createView() { return nullptr; }

        /// @note Thread safe, as long as you do not attempt to load into the same view from multiple threads.

        virtual void preload(View* view, const osg::Vec3f& viewPoint, const osg::Vec4i& cellgrid,
            std::atomic<bool>& abort, Loading::Reporter& reporter)
        {
        }

        virtual void rebuildViews() {}

        virtual void reportStats(unsigned int frameNumber, Misc::FrameStats* stats) {}

        virtual void setViewDistance(float distance) {}

        ESM::RefId getWorldspace() { return mWorldspace; }

        Storage* getStorage() { return mStorage; }

        void setActiveGrid(const osg::Vec4i& grid) { mActiveGrid = grid; }

    protected:
        Storage* mStorage;

        Resource::ResourceSystem* mResourceSystem;
        bool mBorderVisible;

        std::set<std::pair<int, int>> mLoadedCells;

        osg::Vec4i mActiveGrid;
        ESM::RefId mWorldspace;
    };
}

#endif
