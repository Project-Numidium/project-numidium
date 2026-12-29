#include "pagesource.hpp"
#include <components/misc/vector.hpp>

#include "quadtreeworld.hpp"
#include "storage.hpp"
#include "topology.hpp"
#include <stdexcept>

#include <components/esm/util.hpp>
#include <components/render/hierarchy.hpp>
#include <components/sceneutil/placement.hpp>

#include <map>

namespace Terrain
{
    void buildTerrainTopology(unsigned width, unsigned flags, Render::Mesh& mesh)
    {
        if (width < 2)
            throw std::invalid_argument("Terrain requires at least two vertices per edge");
        mesh.mIndices.clear();
        mesh.mUV.clear();
        stitch(&mesh.mIndices, flags, width);
        mesh.mUV.reserve(size_t(width) * width);
        for (unsigned col = 0; col < width; ++col)
            for (unsigned row = 0; row < width; ++row)
                mesh.mUV.emplace_back(col / static_cast<float>(width - 1), row / static_cast<float>(width - 1));
    }

    struct PageSource::Impl
    {
        PageView mView;
        std::vector<std::shared_ptr<const Page>> mRoots;
        std::map<std::shared_ptr<const Land>, std::uint64_t> mKeys;
        std::vector<std::uint64_t> mTiles;
        std::vector<SceneUtil::PlacementPtr> mObjects;
        std::uint64_t mNext = 1;
        SceneUtil::PlacementSource mBinding;
    };

    PageSource::PageSource()
        : mImpl(std::make_unique<Impl>())
    {
    }
    PageSource::~PageSource() = default;

    void PageSource::reset()
    {
        auto& state = *mImpl;
        state.mView = {};
        state.mRoots.clear();
        state.mObjects.clear();
        state.mKeys.clear();
        state.mTiles.clear();
        state.mBinding.setRoots({}, 0);
    }

    bool PageSource::select(QuadTreeWorld& world, const glm::dvec3& eye, double referenceTime)
    {
        auto& state = *mImpl;
        world.selectPages(state.mView, Misc::Vec3f(float(eye.x), float(eye.y), float(eye.z)), referenceTime);
        const auto& pages = state.mView.mPages;
        if (pages == state.mRoots)
            return false;

        state.mRoots.clear();
        state.mObjects.clear();
        state.mTiles.clear();
        decltype(state.mKeys) keys;
        for (const auto& page : pages)
        {
            state.mRoots.push_back(page);
            auto old = state.mKeys.find(page->mLand);
            const auto id = old == state.mKeys.end() ? state.mNext++ : old->second;
            state.mTiles.push_back(id);
            keys.emplace(page->mLand, id);
            for (const auto& objects : page->mObjects)
                if (objects->mRoot)
                    state.mObjects.push_back(objects->mRoot);
        }
        state.mKeys = std::move(keys);
        return true;
    }

    const Render::Hierarchy& PageSource::objects(unsigned frame, unsigned mask)
    {
        mImpl->mBinding.setRoots(mImpl->mObjects, mask);
        return mImpl->mBinding.sample({ frame, 0., 0., false });
    }

    std::span<const std::uint64_t> PageSource::tiles() const
    {
        return mImpl->mTiles;
    }

    LandTile PageSource::tile(QuadTreeWorld& world, size_t index) const
    {
        const auto& page = *mImpl->mView.mPages.at(index);
        const auto& mesh = *page.mLand->mRoot->staticModel()->mScene.mNodes.front().mMesh;
        LandTile tile;
        tile.mPositions = std::as_bytes(std::span(mesh.mPositions));
        tile.mCount = static_cast<unsigned>(mesh.mPositions.size());
        tile.mNormals = std::as_bytes(std::span(mesh.mNormals));
        tile.mColors = std::as_bytes(std::span(page.mLand->mColors));
        tile.mUV = std::as_bytes(std::span(mesh.mUV));
        tile.mIndices = mesh.mIndices;

        auto& storage = *world.getStorage();
        const auto space = world.getWorldspace();
        const double scale = storage.getCellWorldSize(space);
        tile.mOrigin = { page.mCenter.x() * scale, page.mCenter.y() * scale, 0.0 };
        tile.mCenter = tile.mOrigin + mesh.mBounds.mCenter;
        tile.mRadius = mesh.mBounds.mRadius;
        tile.mCentered = ESM::isEsm4Ext(space);
        tile.mGrid = { page.mCenter.x() - .5f * page.mSize, page.mCenter.y() - .5f * page.mSize, page.mSize };

        // Keep blend map resolution bounded at composite levels of detail.
        tile.mRegions = std::max(1, static_cast<int>(page.mSize));
        const float size = page.mSize / tile.mRegions;
        tile.mRepeat = static_cast<float>(storage.getTextureTileCount(size, space));
        for (int y = 0; y < tile.mRegions; ++y)
            for (int x = 0; x < tile.mRegions; ++x)
            {
                const auto center
                    = page.mCenter + Misc::Vec2f(x + .5f - .5f * tile.mRegions, y + .5f - .5f * tile.mRegions) * size;
                Storage::ImageVector masks;
                std::vector<LayerInfo> layers;
                storage.getBlendmaps(size, center, masks, layers, space);
                for (size_t i = 0; i < layers.size(); ++i)
                    tile.mLayers.push_back({ x, y, std::string(layers[i].mDiffuseMap.value()),
                        masks.empty() ? BlendMap{} : std::move(masks.at(i)), i == 0 });
            }
        return tile;
    }
}
