#include "globalmap.hpp"

#include <osg/Image>
#include <osg/Texture2D>

#include <components/sceneutil/textureimage.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/settings/values.hpp>

#include <components/debug/debuglog.hpp>

#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>

#include <components/sceneutil/workqueue.hpp>

#include <components/vfs/pathutil.hpp>

#include <components/esm3/globalmap.hpp>
#include <components/esm3/loadland.hpp>

#include "../mwbase/environment.hpp"

#include "../mwworld/esmstore.hpp"

#include "localmap.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <optional>
#include <utility>

namespace
{

    std::shared_ptr<MyGUIPlatform::RgbaStream> makeTexture(const std::shared_ptr<Render::Image>& image)
    {
        auto texture = std::make_shared<MyGUIPlatform::RgbaStream>();
        texture->mPixels = { image, &image->mPixels };
        texture->mWidth = image->mWidth;
        texture->mHeight = image->mHeight;
        return texture;
    }
}

namespace MWRender
{

    class CreateMapWorkItem : public SceneUtil::WorkItem
    {
    public:
        CreateMapWorkItem(int width, int height, int minX, int minY, int maxX, int maxY, int cellSize,
            const MWWorld::Store<ESM::Land>& landStore, const osg::Image& colorLut)
            : mWidth(width)
            , mHeight(height)
            , mMinX(minX)
            , mMinY(minY)
            , mMaxX(maxX)
            , mMaxY(maxY)
            , mCellSize(cellSize)
            , mLandStore(landStore)
        {
            for (unsigned i = 0; i < mColorLut.size(); ++i)
            {
                const auto color = colorLut.getColor(i, 0);
                for (int c = 0; c < 3; ++c)
                    mColorLut[i][c] = static_cast<std::uint8_t>(std::lround(std::clamp(color[c], 0.f, 1.f) * 255.f));
                mColorLut[i][3] = 255;
            }
        }

        void doWork() override
        {
            try
            {
                generate();
            }
            catch (...)
            {
                mError = std::current_exception();
            }
        }

        void generate()
        {
            auto image = std::make_shared<Render::Image>(mWidth, mHeight);
            mAlpha.resize(size_t(mWidth) * mHeight);

            for (int x = mMinX; x <= mMaxX; ++x)
            {
                for (int y = mMinY; y <= mMaxY; ++y)
                {
                    const ESM::Land* land = mLandStore.search(x, y);

                    for (int cellY = 0; cellY < mCellSize; ++cellY)
                    {
                        for (int cellX = 0; cellX < mCellSize; ++cellX)
                        {
                            int vertexX = (cellX * 9) / mCellSize; // 0..8
                            int vertexY = (cellY * 9) / mCellSize; // 0..8

                            int texelX = (x - mMinX) * mCellSize + cellX;
                            int texelY = (y - mMinY) * mCellSize + cellY;

                            int lutIndex = 0;
                            // Converting [-128; 127] WNAM range to [0; 255] index
                            if (land != nullptr && (land->mDataTypes & ESM::Land::DATA_WNAM))
                                lutIndex = static_cast<int>(land->mWnam[vertexY * 9 + vertexX]) + 128;

                            const auto pixel = size_t(mHeight - 1 - texelY) * mWidth + texelX;
                            std::ranges::copy(mColorLut[lutIndex], image->mPixels.data() + pixel * 4);
                            mAlpha[pixel] = lutIndex < 128 ? 0 : 255;
                        }
                    }
                }
            }
            mBaseTexture = makeTexture(image);
            mOverlayImage = std::make_shared<Render::Image>(mWidth, mHeight);
        }

        std::exception_ptr mError;
        int mWidth, mHeight;
        int mMinX, mMinY, mMaxX, mMaxY;
        int mCellSize;
        const MWWorld::Store<ESM::Land>& mLandStore;
        std::array<std::array<std::uint8_t, 4>, 256> mColorLut;

        std::shared_ptr<MyGUIPlatform::RgbaStream> mBaseTexture;
        std::shared_ptr<Render::Image> mOverlayImage;
        std::vector<std::uint8_t> mAlpha;
    };

    struct GlobalMap::WritePng final : public SceneUtil::WorkItem
    {
        Render::ImagePtr mOverlayImage;
        std::vector<char> mImageData;
        std::exception_ptr mError;

        explicit WritePng(Render::ImagePtr overlayImage)
            : mOverlayImage(std::move(overlayImage))
        {
        }

        void doWork() override
        {
            try
            {
                mImageData = Render::encodeImage(*mOverlayImage, "png");
            }
            catch (...)
            {
                mError = std::current_exception();
            }
        }
    };

    GlobalMap::GlobalMap(const std::shared_ptr<SceneUtil::WorkQueue>& workQueue, MapCapture& capture)
        : mCapture(capture)
        , mWorkQueue(workQueue)
        , mWidth(0)
        , mHeight(0)
        , mMinX(0)
        , mMaxX(0)
        , mMinY(0)
        , mMaxY(0)
    {
    }

    GlobalMap::~GlobalMap()
    {
        if (mWorkItem)
            mWorkItem->waitTillDone();
    }

    void GlobalMap::render(std::string_view palette, int pixelsPerCell)
    {
        mPixelsPerCell = pixelsPerCell;
        const MWWorld::ESMStore& esmStore = *MWBase::Environment::get().getESMStore();

        // get the size of the world
        MWWorld::Store<ESM::Cell>::iterator it = esmStore.get<ESM::Cell>().extBegin();
        for (; it != esmStore.get<ESM::Cell>().extEnd(); ++it)
        {
            if (it->getGridX() < mMinX)
                mMinX = it->getGridX();
            if (it->getGridX() > mMaxX)
                mMaxX = it->getGridX();
            if (it->getGridY() < mMinY)
                mMinY = it->getGridY();
            if (it->getGridY() > mMaxY)
                mMaxY = it->getGridY();
        }

        const int cellSize = mPixelsPerCell;

        mWidth = cellSize * (mMaxX - mMinX + 1);
        mHeight = cellSize * (mMaxY - mMinY + 1);

        // Load color LUT texture
        const VFS::Path::Normalized colorLutPath(palette);
        auto resourceSystem = MWBase::Environment::get().getResourceSystem();
        osg::ref_ptr<osg::Image> colorLut = SceneUtil::textureImage(resourceSystem->getImageManager()->getImage(colorLutPath));

        // Validate LUT dimensions
        if (!colorLut || colorLut->s() != 256 || colorLut->t() != 1)
        {
            throw std::runtime_error("Global map color LUT must be 256x1 pixels, got "
                + std::to_string(colorLut ? colorLut->s() : 0) + "x" + std::to_string(colorLut ? colorLut->t() : 0));
        }

        // Tiles without height data use palette entry zero.
        mBackgroundColor = colorLut->getColor(0);
        mWorkItem = std::make_shared<CreateMapWorkItem>(
            mWidth, mHeight, mMinX, mMinY, mMaxX, mMaxY, cellSize, esmStore.get<ESM::Land>(), *colorLut);
        mWorkQueue->addWorkItem(mWorkItem);
    }

    void GlobalMap::worldPosToImageSpace(float x, float z, float& imageX, float& imageY)
    {
        imageX = (float(x / float(Constants::CellSizeInUnits) - mMinX) / (mMaxX - mMinX + 1)) * getWidth();

        imageY = (1.f - float(z / float(Constants::CellSizeInUnits) - mMinY) / (mMaxY - mMinY + 1)) * getHeight();
    }

    void GlobalMap::resetOverlay()
    {
        mPendingTiles = std::make_shared<unsigned>(0);
        mWritePng.reset();
        std::ranges::fill(mOverlayImage->mPixels, 0);
        ++mOverlayTexture->mRevision;
    }

    void GlobalMap::paint(const Render::Image& source, int x, int y, int width, int height, int left, int top,
        int right, int bottom)
    {
        if (width <= 0 || height <= 0 || right <= left || bottom <= top)
            return;
        if (left < 0 || top < 0 || right > source.mWidth || bottom > source.mHeight || x < 0 || y < 0
            || x > mWidth - width || y > mHeight - height)
            throw std::runtime_error("Invalid atlas region");

        // Existing atlas cells sample normalized coordinates against the last texel index.
        // Round down in the original south-to-north direction before converting rows.
        const float u0 = float(left) / source.mWidth;
        const float v0 = float(top) / source.mHeight;
        const float u1 = float(right) / source.mWidth;
        const float v1 = float(bottom) / source.mHeight;
        for (int row = 0; row < height; ++row)
        {
            const float v = 1.f - v1 + (height - row - 0.5f) * (v1 - v0) / height;
            const int sy = source.mHeight - 1 - static_cast<int>(v * (source.mHeight - 1));
            for (int column = 0; column < width; ++column)
            {
                const float u = u0 + (column + 0.5f) * (u1 - u0) / width;
                const int sx = static_cast<int>(u * (source.mWidth - 1));
                const auto dst = size_t(y + row) * mWidth + x + column;
                const auto src = size_t(sy) * source.mWidth + sx;
                auto* pixel = &mOverlayImage->mPixels[dst * 4];
                std::copy_n(&source.mPixels[src * 4], 4, pixel);
                pixel[3] &= mAlpha[dst];
            }
        }
        ++mOverlayTexture->mRevision;
    }

    void GlobalMap::exploreCell(int cellX, int cellY, LocalMap& localMap)
    {
        ensureLoaded();

        osg::ref_ptr<osg::Texture2D> localMapTexture = localMap.getMapTexture(cellX, cellY);
        if (!localMapTexture)
            return;

        const int cellSize = mPixelsPerCell;
        const int originX = (cellX - mMinX) * cellSize;
        // +1 because we want the top left corner of the cell, not the bottom left
        const int originY = (cellY - mMinY + 1) * cellSize;

        if (cellX > mMaxX || cellX < mMinX || cellY > mMaxY || cellY < mMinY)
            return;

        ++*mPendingTiles;
        mCapture.captureTile(*localMapTexture, [this, token = std::weak_ptr(mPendingTiles), originX,
                                                  y = mHeight - originY, cellSize](const Render::Image& tile) {
            if (auto pending = token.lock())
            {
                --*pending;
                paint(tile, originX, y, cellSize, cellSize, 0, 0, tile.mWidth, tile.mHeight);
            }
        });
    }

    void GlobalMap::clear()
    {
        ensureLoaded();
        resetOverlay();
    }

    void GlobalMap::write(ESM::GlobalMap& map, bool refresh)
    {
        ensureLoaded();

        map.mBounds.mMinX = mMinX;
        map.mBounds.mMaxX = mMaxX;
        map.mBounds.mMinY = mMinY;
        map.mBounds.mMaxY = mMaxY;

        if (auto job = std::exchange(mWritePng, nullptr))
        {
            job->waitTillDone();
            if (!refresh)
            {
                if (job->mError)
                    std::rethrow_exception(job->mError);
                map.mImageData = std::move(job->mImageData);
                return;
            }
        }

        map.mImageData = Render::encodeImage(*mOverlayImage, "png");
    }

    struct Box
    {
        int mLeft, mTop, mRight, mBottom;

        Box(int left, int top, int right, int bottom)
            : mLeft(left)
            , mTop(top)
            , mRight(right)
            , mBottom(bottom)
        {
        }
        bool operator==(const Box& other) const
        {
            return mLeft == other.mLeft && mTop == other.mTop && mRight == other.mRight && mBottom == other.mBottom;
        }
    };

    void GlobalMap::read(ESM::GlobalMap& map)
    {
        ensureLoaded();

        const ESM::GlobalMap::Bounds& bounds = map.mBounds;

        if (bounds.mMaxX - bounds.mMinX < 0)
            return;
        if (bounds.mMaxY - bounds.mMinY < 0)
            return;

        if (bounds.mMinX > bounds.mMaxX || bounds.mMinY > bounds.mMaxY)
            throw std::runtime_error("invalid map bounds");

        if (map.mImageData.empty())
            return;

        const auto decode = [&]() -> std::optional<Render::Image> {
            try
            {
                return Render::decodePng(map.mImageData);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Error) << "Cannot read map overlay: " << e.what();
                return std::nullopt;
            }
        };
        auto image = decode();
        if (!image)
            return;
        const int imageWidth = image->mWidth;
        const int imageHeight = image->mHeight;

        int xLength = (bounds.mMaxX - bounds.mMinX + 1);
        int yLength = (bounds.mMaxY - bounds.mMinY + 1);

        // Size of one cell in image space
        int cellImageSizeSrc = imageWidth / xLength;
        if (int(imageHeight / yLength) != cellImageSizeSrc)
            throw std::runtime_error("cell size must be quadratic");

        // If cell bounds of the currently loaded content and the loaded savegame do not match,
        // we need to resize source/dest boxes to accommodate
        // This means nonexisting cells will be dropped silently
        const int cellImageSizeDst = mPixelsPerCell;

        // Completely off-screen? -> no need to blit anything
        if (bounds.mMaxX < mMinX || bounds.mMaxY < mMinY || bounds.mMinX > mMaxX || bounds.mMinY > mMaxY)
            return;

        int leftDiff = (mMinX - bounds.mMinX);
        int topDiff = (bounds.mMaxY - mMaxY);
        int rightDiff = (bounds.mMaxX - mMaxX);
        int bottomDiff = (mMinY - bounds.mMinY);

        Box srcBox(std::max(0, leftDiff * cellImageSizeSrc), std::max(0, topDiff * cellImageSizeSrc),
            std::min(imageWidth, imageWidth - rightDiff * cellImageSizeSrc),
            std::min(imageHeight, imageHeight - bottomDiff * cellImageSizeSrc));

        Box destBox(std::max(0, -leftDiff * cellImageSizeDst), std::max(0, -topDiff * cellImageSizeDst),
            std::min(mWidth, mWidth + rightDiff * cellImageSizeDst),
            std::min(mHeight, mHeight + bottomDiff * cellImageSizeDst));

        resetOverlay();
        if (srcBox == destBox && imageWidth == mWidth && imageHeight == mHeight)
            mOverlayImage->mPixels = std::move(image->mPixels);
        else
            paint(*image, destBox.mLeft, destBox.mTop, destBox.mRight - destBox.mLeft,
                destBox.mBottom - destBox.mTop, srcBox.mLeft, srcBox.mTop, srcBox.mRight, srcBox.mBottom);
    }

    std::unique_ptr<MyGUI::ITexture> GlobalMap::makeBaseGuiTexture()
    {
        ensureLoaded();
        return std::make_unique<MyGUIPlatform::OSGTexture>(mBaseTexture);
    }

    std::unique_ptr<MyGUI::ITexture> GlobalMap::makeOverlayGuiTexture()
    {
        ensureLoaded();
        return std::make_unique<MyGUIPlatform::OSGTexture>(mOverlayTexture);
    }

    void GlobalMap::ensureLoaded()
    {
        if (mWorkItem)
        {
            mWorkItem->waitTillDone();
            if (mWorkItem->mError)
                std::rethrow_exception(mWorkItem->mError);

            mOverlayImage = mWorkItem->mOverlayImage;
            mBaseTexture = mWorkItem->mBaseTexture;
            mAlpha = std::move(mWorkItem->mAlpha);
            mOverlayTexture = makeTexture(mOverlayImage);
            mPendingTiles = std::make_shared<unsigned>(0);
            mWorkItem = nullptr;
        }
    }

    void GlobalMap::asyncWritePng()
    {
        ensureLoaded();
        auto job = std::make_shared<WritePng>(std::make_shared<Render::Image>(*mOverlayImage));
        mWorkQueue->addWorkItem(job, /*front=*/true);
        mWritePng = std::move(job);
    }

    bool GlobalMap::pngReady() const
    {
        return mWritePng && mWritePng->isDone();
    }
}
