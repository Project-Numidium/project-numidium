#ifndef GAME_RENDER_GLOBALMAP_H
#define GAME_RENDER_GLOBALMAP_H

#include <components/misc/vector.hpp>
#include <components/render/image.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <vector>


namespace MyGUIPlatform
{
    struct RgbaStream;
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
        Misc::Vec4f getBackgroundColor() const { return mBackgroundColor; }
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
        Misc::Vec4f mBackgroundColor;
        struct WritePng;

        void resetOverlay();
        void paint(const Render::Image& source, int x, int y, int width, int height, int left, int top,
            int right, int bottom);

        MapCapture& mCapture;
        // A new token invalidates callbacks on clear, reload and destruction.
        std::shared_ptr<unsigned> mPendingTiles = std::make_shared<unsigned>(0);
        std::shared_ptr<MyGUIPlatform::RgbaStream> mBaseTexture;
        std::shared_ptr<MyGUIPlatform::RgbaStream> mOverlayTexture;
        std::shared_ptr<Render::Image> mOverlayImage;
        std::vector<std::uint8_t> mAlpha;

        std::shared_ptr<SceneUtil::WorkQueue> mWorkQueue;
        std::shared_ptr<CreateMapWorkItem> mWorkItem;
        std::shared_ptr<WritePng> mWritePng;

        int mWidth;
        int mHeight;

        int mMinX, mMaxX, mMinY, mMaxY;
    };

}

#endif
