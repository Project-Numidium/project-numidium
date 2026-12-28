#ifndef GAME_RENDER_GLOBALMAP_H
#define GAME_RENDER_GLOBALMAP_H

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <osg/Vec4>
#include <osg/ref_ptr>

namespace osg
{
    class Texture2D;
    class Image;
}

namespace MyGUI
{
    class ITexture;
}

namespace ESM
{
    struct GlobalMap;
}

namespace SceneUtil
{
    class WorkQueue;
}

namespace MWRender
{

    class CreateMapWorkItem;
    class LocalMap;
    class MapCapture;

    class GlobalMap
    {
    public:
        GlobalMap(const std::shared_ptr<SceneUtil::WorkQueue>& workQueue, MapCapture& capture);
        ~GlobalMap();

        void render(std::string_view palette, int pixelsPerCell);

        int getPixelsPerCell() const { return mPixelsPerCell; }
        osg::Vec4 getBackgroundColor() const { return mBackgroundColor; }
        int getWidth() const { return mWidth; }
        int getHeight() const { return mHeight; }

        void worldPosToImageSpace(float x, float z, float& imageX, float& imageY);

        void exploreCell(int cellX, int cellY, LocalMap& localMap);

        /// Clears the overlay
        void clear();

        void write(ESM::GlobalMap& map, bool refresh);
        void read(ESM::GlobalMap& map);

        std::unique_ptr<MyGUI::ITexture> makeBaseGuiTexture();
        std::unique_ptr<MyGUI::ITexture> makeOverlayGuiTexture();

        void ensureLoaded();

        void asyncWritePng();
        bool writingPng() const { return mWritePng != nullptr; }
        bool pngReady() const;
        bool overlayPending() const { return *mPendingTiles != 0; }

    private:
        int mPixelsPerCell = 0;
        osg::Vec4 mBackgroundColor;
        struct WritePng;

        /**
         * Request rendering a 2d quad onto mOverlayTexture.
         * x, y, width and height are the destination coordinates (top-left coordinate origin)
         * @param cpuCopy copy the resulting render onto mOverlayImage as well?
         */
        void requestOverlayTextureUpdate(int x, int y, int width, int height, osg::ref_ptr<osg::Texture2D> texture,
            bool clear, bool cpuCopy, float srcLeft = 0.f, float srcTop = 0.f, float srcRight = 1.f,
            float srcBottom = 1.f);

        MapCapture& mCapture;
        // A new token invalidates callbacks on clear, reload and destruction.
        std::shared_ptr<unsigned> mPendingTiles = std::make_shared<unsigned>(0);
        osg::ref_ptr<osg::Texture2D> mBaseTexture;
        osg::ref_ptr<osg::Texture2D> mAlphaTexture;

        osg::ref_ptr<osg::Texture2D> mOverlayTexture;

        // CPU copy of overlay
        osg::ref_ptr<osg::Image> mOverlayImage;

        std::shared_ptr<SceneUtil::WorkQueue> mWorkQueue;
        std::shared_ptr<CreateMapWorkItem> mWorkItem;
        std::shared_ptr<WritePng> mWritePng;

        int mWidth;
        int mHeight;

        int mMinX, mMaxX, mMinY, mMaxY;
    };

}

#endif
