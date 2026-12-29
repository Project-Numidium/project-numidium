#include "quadtreeworld.hpp"
#include <components/misc/bounds.hpp>

#include <limits>
#include <tuple>

#include <components/esm/util.hpp>
#include <components/loadinglistener/reporter.hpp>
#include <components/misc/mathutil.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/resourcemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/placement.hpp>

#include "pagesource.hpp"
#include "quadtreenode.hpp"
#include "storage.hpp"
#include "viewdata.hpp"

namespace
{
    unsigned int Log2(unsigned int n)
    {
        unsigned int targetlevel = 0;
        while (n >>= 1)
            ++targetlevel;
        return targetlevel;
    }

}

namespace Terrain
{

    class DefaultLodCallback : public LodCallback
    {
    public:
        DefaultLodCallback(float factor, float minSize, float viewDistance, const Misc::Vec4i& grid,
            int cellSizeInUnits, float distanceModifier = 0.f)
            : mFactor(factor)
            , mMinSize(minSize)
            , mViewDistance(viewDistance)
            , mActiveGrid(grid)
            , mDistanceModifier(distanceModifier)
            , mCellSizeInUnits(cellSizeInUnits)
        {
        }

        ReturnValue isSufficientDetail(QuadTreeNode* node, float dist) override
        {
            const Misc::Vec2f& center = node->getCenter();
            bool activeGrid = (center.x() > mActiveGrid.x() && center.y() > mActiveGrid.y()
                && center.x() < mActiveGrid.z() && center.y() < mActiveGrid.w());

            if (node->getSize() > 1)
            {
                float halfSize = node->getSize() / 2;
                Misc::Vec4i nodeBounds(static_cast<int>(center.x() - halfSize), static_cast<int>(center.y() - halfSize),
                    static_cast<int>(center.x() + halfSize), static_cast<int>(center.y() + halfSize));
                bool intersects = (std::max(nodeBounds.x(), mActiveGrid.x()) < std::min(nodeBounds.z(), mActiveGrid.z())
                    && std::max(nodeBounds.y(), mActiveGrid.y()) < std::min(nodeBounds.w(), mActiveGrid.w()));
                // to prevent making chunks who will cross the activegrid border
                if (intersects)
                    return Deeper;
            }
            dist = std::max(0.f, dist + mDistanceModifier);
            // The active grid must stay complete for scene/object paging synchronization.
            if (!activeGrid && (mViewDistance == 0.f || dist > mViewDistance))
                return StopTraversal;
            return getNativeLodLevel(node, mMinSize)
                    <= convertDistanceToLodLevel(dist, mMinSize, mFactor, mCellSizeInUnits)
                ? StopTraversalAndUse
                : Deeper;
        }
        static unsigned int getNativeLodLevel(const QuadTreeNode* node, float minSize)
        {
            return Log2(static_cast<unsigned int>(node->getSize() / minSize));
        }
        static unsigned int convertDistanceToLodLevel(float dist, float minSize, float factor, int cellSize)
        {
            return Log2(static_cast<unsigned int>(dist / (cellSize * minSize * factor)));
        }

    private:
        float mFactor;
        float mMinSize;
        float mViewDistance;
        Misc::Vec4i mActiveGrid;
        float mDistanceModifier;
        int mCellSizeInUnits;
    };

    class QuadTreeBuilder
    {
    public:
        QuadTreeBuilder(Terrain::Storage* storage, float minSize, ESM::RefId worldspace)
            : mStorage(storage)
            , mMinX(0.f)
            , mMaxX(0.f)
            , mMinY(0.f)
            , mMaxY(0.f)
            , mMinSize(minSize)
            , mWorldspace(worldspace)
        {
        }

        void build()
        {
            mStorage->getBounds(mMinX, mMaxX, mMinY, mMaxY, mWorldspace);

            int origSizeX = static_cast<int>(mMaxX - mMinX);
            int origSizeY = static_cast<int>(mMaxY - mMinY);

            // Dividing a quad tree only works well for powers of two, so round up to the nearest one
            int size = Misc::nextPowerOfTwo(std::max(origSizeX, origSizeY));

            float centerX = (mMinX + mMaxX) / 2.f + (size - origSizeX) / 2.f;
            float centerY = (mMinY + mMaxY) / 2.f + (size - origSizeY) / 2.f;

            mRootNode = std::make_unique<QuadTreeNode>(
                nullptr, Root, static_cast<float>(size), Misc::Vec2f(centerX, centerY));
            addChildren(mRootNode.get());
            mRootNode->initNeighbours();
        }

        void addChildren(QuadTreeNode* parent)
        {
            float halfSize = parent->getSize() / 2.f;
            Misc::Boundsf boundingBox;
            for (unsigned int i = 0; i < 4; ++i)
            {
                std::unique_ptr<QuadTreeNode> child = addChild(parent, static_cast<ChildDirection>(i), halfSize);
                if (child)
                {
                    boundingBox.expandBy(child->getBoundingBox());
                    parent->addChildNode(std::move(child));
                }
            }

            if (!boundingBox.valid())
                parent->clearChildren();
            else
                parent->setBoundingBox(boundingBox);
        }

        std::unique_ptr<QuadTreeNode> addChild(QuadTreeNode* parent, ChildDirection direction, float size)
        {
            float halfSize = size / 2.f;
            Misc::Vec2f center;
            switch (direction)
            {
                case SW:
                    center = parent->getCenter() + Misc::Vec2f(-halfSize, -halfSize);
                    break;
                case SE:
                    center = parent->getCenter() + Misc::Vec2f(halfSize, -halfSize);
                    break;
                case NW:
                    center = parent->getCenter() + Misc::Vec2f(-halfSize, halfSize);
                    break;
                case NE:
                    center = parent->getCenter() + Misc::Vec2f(halfSize, halfSize);
                    break;
                default:
                    break;
            }

            auto node = std::make_unique<QuadTreeNode>(parent, direction, size, center);

            if (center.x() - halfSize > mMaxX || center.x() + halfSize < mMinX || center.y() - halfSize > mMaxY
                || center.y() + halfSize < mMinY)
            // Out of bounds of the actual terrain - this will happen because
            // we rounded the size up to the next power of two
            {
                // Still create and return an empty node so as to not break the assumption that each QuadTreeNode has
                // either 4 or 0 children.
                return node;
            }

            // Do not add child nodes for default cells without data.
            // size = 1 means that the single shape covers the whole cell.
            if (node->getSize() == 1
                && !mStorage->hasData(ESM::ExteriorCellLocation(
                    static_cast<int>(center.x() - 0.5f), static_cast<int>(center.y() - 0.5f), mWorldspace)))
                return node;

            if (node->getSize() <= mMinSize)
            {
                // We arrived at a leaf.
                // Since the tree is used for LOD level selection instead of culling, we do not need to load the actual
                // height data here.
                constexpr float minZ = -std::numeric_limits<float>::max();
                constexpr float maxZ = std::numeric_limits<float>::max();
                float cellWorldSize = mStorage->getCellWorldSize(mWorldspace);
                Misc::Boundsf boundingBox(
                    Misc::Vec3f((center.x() - halfSize) * cellWorldSize, (center.y() - halfSize) * cellWorldSize, minZ),
                    Misc::Vec3f(
                        (center.x() + halfSize) * cellWorldSize, (center.y() + halfSize) * cellWorldSize, maxZ));
                node->setBoundingBox(boundingBox);
                return node;
            }
            else
            {
                addChildren(node.get());
                return node;
            }
        }

        std::unique_ptr<QuadTreeNode> getRootNode() { return std::move(mRootNode); }

    private:
        Terrain::Storage* mStorage;

        float mMinX, mMaxX, mMinY, mMaxY;
        float mMinSize;

        std::unique_ptr<QuadTreeNode> mRootNode;
        ESM::RefId mWorldspace;
    };

    using LandKey = std::tuple<Misc::Vec2f, float, unsigned>;
    class LandCache final : public Resource::GenericResourceManager<LandKey, std::shared_ptr<const Land>>
    {

    public:
        using GenericResourceManager::GenericResourceManager;

        void reportStats(unsigned frame, Misc::FrameStats* stats) const override
        {
            Resource::reportStats("Terrain Chunk", frame, mCache->getStats(), *stats);
        }

        std::shared_ptr<const Land> get(
            Storage& storage, ESM::RefId space, const Misc::Vec2f& center, float size, unsigned flags)
        {
            const auto lod = static_cast<unsigned char>(flags >> 16);
            const LandKey key{ center, size, flags };
            if (auto cached = mCache->getRefFromObjectCache(key))
                return cached;

            auto land = std::make_shared<Land>();
            auto model = std::make_shared<Render::StaticModel>();
            auto mesh = std::make_shared<Render::Mesh>();
            storage.fillVertexBuffers(lod, size, center, space, mesh->mPositions, mesh->mNormals, land->mColors);
            const auto width = static_cast<unsigned>((storage.getCellVertices(space) - 1) * size / (1u << lod) + 1);
            buildTerrainTopology(width, flags, *mesh);
            glm::vec3 low = mesh->mPositions.front(), high = low;
            for (const auto& p : mesh->mPositions)
            {
                low = glm::min(low, p);
                high = glm::max(high, p);
            }
            model->mMin = low;
            model->mMax = high;
            mesh->mBounds = { (model->mMin + model->mMax) * .5, glm::length(model->mMax - model->mMin) * .5 };
            model->mScene.mNodes.emplace_back().mMesh = mesh;
            model->mScene.mRoots.push_back(0);
            land->mRoot = std::make_shared<SceneUtil::Placement>();
            land->mRoot->setPosition(Misc::Vec3f(center.x(), center.y(), 0) * storage.getCellWorldSize(space));
            land->mRoot->setStaticModel(model, true);
            mCache->addEntryToObjectCache(key, land);
            return land;
        }
    };

    QuadTreeWorld::QuadTreeWorld(Resource::ResourceSystem* resourceSystem, Storage* storage, float lodFactor,
        int vertexLodMod, bool debugChunks, ESM::RefId worldspace, double expiryDelay)
        : World(resourceSystem, storage, worldspace)
        , mLand(std::make_unique<LandCache>(nullptr, expiryDelay))
        , mDebugChunks(debugChunks)
        , mViewDataMap(std::make_unique<ViewDataMap>())
        , mQuadTreeBuilt(false)
        , mLodFactor(lodFactor)
        , mVertexLodMod(vertexLodMod)
        , mViewDistance(std::numeric_limits<float>::max())
        , mMinSize(ESM::isEsm4Ext(worldspace) ? 1 / 2.f : 1 / 8.f)
    {
        mResourceSystem->addResourceManager(mLand.get());
    }

    QuadTreeWorld::~QuadTreeWorld()
    {
        mResourceSystem->removeResourceManager(mLand.get());
    }

    void QuadTreeWorld::clearAssociatedCaches()
    {
        mLand->clearCache();
    }

    /// get the level of vertex detail to render this node at, expressed relative to the native resolution of the vertex
    /// data set, NOT relative to mMinSize as is the case with node LODs.
    unsigned int getVertexLod(QuadTreeNode* node, int vertexLodMod)
    {
        unsigned int vertexLod = DefaultLodCallback::getNativeLodLevel(node, 1);
        if (vertexLodMod > 0)
        {
            vertexLod = static_cast<unsigned int>(std::max(0, static_cast<int>(vertexLod) - vertexLodMod));
        }
        else if (vertexLodMod < 0)
        {
            float size = node->getSize();
            // Stop to simplify at this level since with size = 1 the node already covers the whole cell and has
            // getCellVertices() vertices.
            while (size < 1)
            {
                size *= 2;
                vertexLodMod = std::min(0, vertexLodMod + 1);
            }
            vertexLod += std::abs(vertexLodMod);
        }
        return vertexLod;
    }

    /// get the flags to use for stitching in the index buffer so that chunks of different LOD connect seamlessly
    unsigned int getLodFlags(QuadTreeNode* node, unsigned int ourVertexLod, int vertexLodMod, const ViewData* vd)
    {
        unsigned int lodFlags = 0;
        for (unsigned int i = 0; i < 4; ++i)
        {
            QuadTreeNode* neighbour = node->getNeighbour(static_cast<Direction>(i));

            // If the neighbour isn't currently rendering itself,
            // go up until we find one. NOTE: We don't need to go down,
            // because in that case neighbour's detail would be higher than
            // our detail and the neighbour would handle stitching by itself.
            while (neighbour && !vd->contains(neighbour))
                neighbour = neighbour->getParent();
            unsigned int lod = 0;
            if (neighbour)
                lod = getVertexLod(neighbour, vertexLodMod);

            if (lod <= ourVertexLod) // We only need to worry about neighbours less detailed than we are -
                lod = 0; // neighbours with more detail will do the stitching themselves
            // Use 4 bits for each LOD delta
            if (lod > 0)
            {
                lodFlags |= (lod - ourVertexLod) << (4 * i);
            }
        }
        // Use the remaining bits for our vertex LOD
        lodFlags |= (ourVertexLod << (4 * 4));
        return lodFlags;
    }

    void QuadTreeWorld::loadPage(ViewDataEntry& entry, ViewData* vd, const Misc::Vec4i& gridbounds)
    {
        if (!vd->hasChanged() && entry.mPage)
            return;

        if (vd->hasChanged())
        {
            vd->buildNodeIndex();

            unsigned int ourVertexLod = getVertexLod(entry.mNode, mVertexLodMod);
            // have to recompute the lodFlags in case a neighbour has changed LOD.
            unsigned int lodFlags = getLodFlags(entry.mNode, ourVertexLod, mVertexLodMod, vd);
            if (lodFlags != entry.mLodFlags)
            {
                entry.mPage = nullptr;
                entry.mLodFlags = lodFlags;
            }
        }

        if (!entry.mPage)
        {
            const Misc::Vec2f& center = entry.mNode->getCenter();
            bool activeGrid = (center.x() > gridbounds.x() && center.y() > gridbounds.y() && center.x() < gridbounds.z()
                && center.y() < gridbounds.w());

            auto page = std::make_shared<Page>();
            page->mCenter = center;
            page->mSize = entry.mNode->getSize();
            page->mLand = mLand->get(*mStorage, mWorldspace, center, page->mSize, entry.mLodFlags);
            for (auto* manager : mChunkManagers)
            {
                auto chunk = manager->getChunk(page->mSize, center,
                    static_cast<unsigned char>(DefaultLodCallback::getNativeLodLevel(entry.mNode, mMinSize)),
                    entry.mLodFlags, activeGrid, vd->getViewPoint());
                if (chunk)
                    page->mObjects.push_back(std::move(chunk));
            }
            entry.mPage = std::move(page);
        }
    }

    void QuadTreeWorld::selectPages(PageView& pages, const Misc::Vec3f& viewPoint, double referenceTime)
    {
        ensureQuadTreeBuilt();
        bool needsUpdate = true;
        ViewData* vd = mViewDataMap->getViewData(pages.mViewKey, viewPoint, mActiveGrid, needsUpdate);
        if (needsUpdate)
        {
            vd->reset();
            DefaultLodCallback lodCallback(
                mLodFactor, mMinSize, mViewDistance, mActiveGrid, ESM::getCellSize(mWorldspace));
            mRootNode->traverseNodes(vd, viewPoint, &lodCallback);
        }

        pages.mPages.clear();
        for (unsigned i = 0; i < vd->getNumEntries(); ++i)
        {
            auto& entry = vd->getEntry(i);
            loadPage(entry, vd, mActiveGrid);
            pages.mPages.push_back(entry.mPage);
        }

        for (const auto& [cell, page] : mDefaultPages)
            pages.mPages.push_back(page);

        vd->resetChanged();

        if (referenceTime != 0.0)
        {
            vd->setLastUsageTimeStamp(referenceTime);
            mViewDataMap->clearUnusedViews(referenceTime);
        }
    }

    void QuadTreeWorld::ensureQuadTreeBuilt()
    {
        std::lock_guard<std::mutex> lock(mQuadTreeMutex);
        if (mQuadTreeBuilt)
            return;

        QuadTreeBuilder builder(mStorage, mMinSize, mWorldspace);
        builder.build();

        mRootNode = builder.getRootNode();
        mQuadTreeBuilt = true;
    }

    void QuadTreeWorld::enable(bool enabled)
    {
        if (enabled)
            ensureQuadTreeBuilt();
        mEnabled = enabled;
    }

    std::unique_ptr<View> QuadTreeWorld::createView()
    {
        return mViewDataMap->createIndependentView();
    }

    void QuadTreeWorld::preload(View* view, const Misc::Vec3f& viewPoint, const Misc::Vec4i& grid,
        std::atomic<bool>& abort, Loading::Reporter& reporter)
    {
        ensureQuadTreeBuilt();
        const float cellWorldSize = mStorage->getCellWorldSize(mWorldspace);

        ViewData* vd = static_cast<ViewData*>(view);
        vd->setViewPoint(viewPoint);
        vd->setActiveGrid(grid);

        DefaultLodCallback lodCallback(mLodFactor, mMinSize, mViewDistance, grid, static_cast<int>(cellWorldSize));
        mRootNode->traverseNodes(vd, viewPoint, &lodCallback);

        reporter.addTotal(vd->getNumEntries());

        for (unsigned int i = 0, n = vd->getNumEntries(); i < n && !abort; ++i)
        {
            ViewDataEntry& entry = vd->getEntry(i);
            loadPage(entry, vd, grid);
            reporter.addProgress(1);
        }
    }

    void QuadTreeWorld::loadCell(int x, int y)
    {
        World::loadCell(x, y);
        // The tree omits absent LAND records. ESM3 supplies a default seabed for loaded cells.
        if (ESM::isEsm4Ext(mWorldspace) || mStorage->hasData(ESM::ExteriorCellLocation(x, y, mWorldspace)))
            return;
        auto page = std::make_shared<Page>();
        page->mCenter = { x + .5f, y + .5f };
        page->mSize = 1.f;
        page->mLand = mLand->get(*mStorage, mWorldspace, page->mCenter, page->mSize, 0);
        mDefaultPages[{ x, y }] = std::move(page);
    }

    void QuadTreeWorld::unloadCell(int x, int y)
    {
        mDefaultPages.erase({ x, y });
        World::unloadCell(x, y);
    }

    void QuadTreeWorld::addChunkManager(QuadTreeWorld::ChunkManager* m)
    {
        mChunkManagers.push_back(m);
        if (m->getViewDistance())
            m->setMaxLodLevel(
                DefaultLodCallback::convertDistanceToLodLevel(m->getViewDistance() + mViewDataMap->getReuseDistance(),
                    mMinSize, mLodFactor, ESM::getCellSize(mWorldspace)));
    }

    void QuadTreeWorld::rebuildViews()
    {
        mViewDataMap->rebuildViews();
    }

    void QuadTreeWorld::setViewDistance(float viewDistance)
    {
        if (mViewDistance == viewDistance)
            return;
        mViewDistance = viewDistance;
        mViewDataMap->rebuildViews();
    }

}
