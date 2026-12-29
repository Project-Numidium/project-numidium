#ifndef NUMIDIUM_COMPONENTS_TERRAIN_PAGESOURCE_HPP
#define NUMIDIUM_COMPONENTS_TERRAIN_PAGESOURCE_HPP

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Render
{
    struct Hierarchy;
    struct Mesh;
}

namespace Terrain
{
    class QuadTreeWorld;
    void buildTerrainTopology(unsigned width, unsigned flags, Render::Mesh& mesh);

    struct BlendMap
    {
        BlendMap() = default;
        explicit BlendMap(unsigned size)
            : mWidth(size)
            , mHeight(size)
            , mPixels(size_t(size) * size)
        {
        }
        unsigned mWidth = 0, mHeight = 0;
        std::vector<std::uint8_t> mPixels;
    };

    struct LandLayer
    {
        int mX, mY;
        std::string mDiffuse;
        BlendMap mBlend;
        bool mBase;
    };

    // Attribute streams borrow the selected chunk until the next page selection.
    struct LandTile
    {
        unsigned mCount;
        std::span<const std::byte> mPositions, mNormals, mColors, mUV;
        std::vector<unsigned> mIndices;
        glm::dvec3 mOrigin, mCenter;
        double mRadius;
        int mRegions;
        float mRepeat;
        glm::vec3 mGrid;
        bool mCentered;
        std::vector<LandLayer> mLayers;
    };

    // Keep the quadtree and chunk cache on the producer side. A grid move can replace
    // page transforms without invalidating the underlying stitched geometry.
    class PageSource
    {
        struct Impl;
        std::unique_ptr<Impl> mImpl;

    public:
        PageSource();
        ~PageSource();
        void reset();
        bool select(QuadTreeWorld& world, const glm::dvec3& eye, double referenceTime);
        std::function<Render::Hierarchy()> captureObjects(unsigned frame, unsigned mask) const;
        std::span<const std::uint64_t> tiles() const;
        LandTile tile(QuadTreeWorld& world, size_t index) const;
    };
}

#endif
