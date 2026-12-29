#include "pagesource.hpp"

#include "quadtreeworld.hpp"
#include "storage.hpp"
#include "terraindrawable.hpp"

#include <components/esm/util.hpp>
#include <components/sceneutil/frameextractor.hpp>

#include <osg/Image>

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>

namespace Terrain
{
    namespace
    {
        std::span<const std::byte> stream(const osg::Array* array)
        {
            if (!array)
                throw std::runtime_error("Missing terrain vertex attribute");
            return { static_cast<const std::byte*>(array->getDataPointer()), array->getTotalDataSize() };
        }

        BlendMap blend(const osg::Image& source)
        {
            if (source.getPixelSizeInBits() != 8 || !source.data() || source.s() <= 0 || source.t() <= 0)
                throw std::runtime_error("Invalid terrain blend map");
            BlendMap result;
            result.mWidth = source.s();
            result.mHeight = source.t();
            result.mPixels.resize(size_t(result.mWidth) * result.mHeight);
            for (unsigned y = 0; y < result.mHeight; ++y)
                std::memcpy(result.mPixels.data() + size_t(y) * result.mWidth, source.data(0, y), result.mWidth);
            return result;
        }
    }

    struct PageSource::Impl
    {
        PageView mView;
        std::vector<osg::ref_ptr<osg::Group>> mRoots;
        std::map<osg::ref_ptr<osg::Node>, std::uint64_t> mKeys;
        std::vector<std::uint64_t> mTiles;
        std::vector<osg::Group*> mObjects;
        std::uint64_t mNext = 1;
        SceneUtil::SceneBinding mBinding;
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
        world.selectPages(state.mView, osg::Vec3f(float(eye.x), float(eye.y), float(eye.z)), referenceTime);
        const auto& pages = state.mView.mPages;
        if (std::ranges::equal(pages, state.mRoots, {}, &PageView::Page::mRoot))
            return false;

        state.mRoots.clear();
        state.mObjects.clear();
        state.mTiles.clear();
        decltype(state.mKeys) keys;
        for (const auto& page : pages)
        {
            auto* root = page.mRoot.get();
            state.mRoots.push_back(root);
            auto& id = state.mTiles.emplace_back(0);
            bool land = false;
            if (root->getNumChildren())
            {
                if (auto* mesh = dynamic_cast<TerrainDrawable*>(root->getChild(0)))
                {
                    land = true;
                    auto old = state.mKeys.find(mesh);
                    id = old == state.mKeys.end() ? state.mNext++ : old->second;
                    keys.emplace(mesh, id);
                }
            }
            if (root->getNumChildren() > unsigned(land))
                state.mObjects.push_back(root);
        }
        state.mKeys = std::move(keys);
        return true;
    }

    const Render::Hierarchy& PageSource::objects(unsigned frame, unsigned mask)
    {
        mImpl->mBinding.setRoots(mImpl->mObjects, mask);
        return mImpl->mBinding.update(frame);
    }

    std::span<const std::uint64_t> PageSource::tiles() const
    {
        return mImpl->mTiles;
    }

    LandTile PageSource::tile(QuadTreeWorld& world, size_t index) const
    {
        const auto& page = mImpl->mView.mPages.at(index);
        const auto& mesh = dynamic_cast<const TerrainDrawable&>(*page.mRoot->getChild(0));
        LandTile tile;
        tile.mPositions = stream(mesh.getVertexArray());
        tile.mCount = mesh.getVertexArray()->getNumElements();
        tile.mNormals = stream(mesh.getNormalArray());
        tile.mColors = stream(mesh.getColorArray());
        tile.mUV = stream(mesh.getTexCoordArray(0));
        const auto* elements = mesh.getPrimitiveSet(0);
        tile.mIndices.resize(elements->getNumIndices());
        for (unsigned i = 0; i < tile.mIndices.size(); ++i)
            tile.mIndices[i] = elements->index(i);

        auto& storage = *world.getStorage();
        const auto space = world.getWorldspace();
        const double scale = storage.getCellWorldSize(space);
        tile.mOrigin = { page.mCenter.x() * scale, page.mCenter.y() * scale, 0.0 };
        const auto& bound = mesh.getBound();
        tile.mCenter = tile.mOrigin + glm::dvec3(bound.center().x(), bound.center().y(), bound.center().z());
        tile.mRadius = bound.radius();
        tile.mCentered = ESM::isEsm4Ext(space);

        // Keep blend map resolution bounded at composite levels of detail.
        tile.mRegions = std::max(1, static_cast<int>(page.mSize));
        const float size = page.mSize / tile.mRegions;
        tile.mRepeat = static_cast<float>(storage.getTextureTileCount(size, space));
        for (int y = 0; y < tile.mRegions; ++y)
            for (int x = 0; x < tile.mRegions; ++x)
            {
                const auto center
                    = page.mCenter + osg::Vec2f(x + .5f - .5f * tile.mRegions, y + .5f - .5f * tile.mRegions) * size;
                Storage::ImageVector masks;
                std::vector<LayerInfo> layers;
                storage.getBlendmaps(size, center, masks, layers, space);
                for (size_t i = 0; i < layers.size(); ++i)
                    tile.mLayers.push_back({ x, y, std::string(layers[i].mDiffuseMap.value()),
                        masks.empty() || !masks.at(i) ? BlendMap{} : blend(*masks[i]), i == 0 });
            }
        return tile;
    }
}
