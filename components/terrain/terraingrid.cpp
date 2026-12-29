#include "terraingrid.hpp"

#include <memory>

#include <components/resource/resourcesystem.hpp>
#include <osg/Group>

#include "chunkmanager.hpp"
#include "storage.hpp"
#include "texturemanager.hpp"
#include "view.hpp"

#include <components/esm/util.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>

namespace Terrain
{

    class MyView : public View
    {
    public:
        osg::ref_ptr<osg::Node> mLoaded;

        void reset() override {}
    };

    TerrainGrid::TerrainGrid(osg::Group* parent, Resource::ResourceSystem* resourceSystem, Storage* storage,
        unsigned int nodeMask, ESM::RefId worldspace, double expiryDelay, unsigned int borderMask)
        : TerrainGrid(parent, storage, worldspace, nodeMask)
    {
        mResourceSystem = resourceSystem;
        mTerrainRoot->setName("Terrain Root");
        mCellBorder = std::make_unique<CellBorder>(
            this, mTerrainRoot.get(), borderMask, mResourceSystem->getEditorSceneManager());
        mTextureManager = std::make_unique<TextureManager>(mResourceSystem->getEditorSceneManager(), expiryDelay);
        mChunkManager = std::make_unique<ChunkManager>(
            mStorage, mResourceSystem->getEditorSceneManager(), mTextureManager.get(), mWorldspace, expiryDelay);
        mChunkManager->setNodeMask(nodeMask);
        mResourceSystem->addResourceManager(mChunkManager.get());
        if (mTextureManager)
            mResourceSystem->addResourceManager(mTextureManager.get());
    }

    TerrainGrid::TerrainGrid(osg::Group* parent, Storage* storage, ESM::RefId worldspace, unsigned nodeMask)
        : World(nullptr, storage, worldspace)
        , mParent(parent)
        , mTerrainRoot(new osg::Group)
        , mNumSplits(ESM::isEsm4Ext(worldspace) ? 2 : 4)
    {
        mTerrainRoot->setNodeMask(nodeMask);
        mParent->addChild(mTerrainRoot);
    }

    TerrainGrid::~TerrainGrid()
    {
        while (!mGrid.empty())
            TerrainGrid::unloadCell(mGrid.begin()->first.first, mGrid.begin()->first.second);
        if (mResourceSystem && mChunkManager)
            mResourceSystem->removeResourceManager(mChunkManager.get());
        if (mResourceSystem && mTextureManager)
            mResourceSystem->removeResourceManager(mTextureManager.get());

        mParent->removeChild(mTerrainRoot);
    }

    void TerrainGrid::updateTextureFiltering()
    {
        if (mTextureManager)
            mTextureManager->updateTextureFiltering();
    }

    void TerrainGrid::clearAssociatedCaches()
    {
        if (mChunkManager)
            mChunkManager->clearCache();
    }

    void TerrainGrid::setBordersVisible(bool visible)
    {
        World::setBordersVisible(visible);
        if (!mCellBorder)
            return;
        if (visible)
        {
            for (const auto& [x, y] : mLoadedCells)
                mCellBorder->createCellBorderGeometry(x, y);
        }
        else
            mCellBorder->destroyCellBorderGeometry();
    }

    void TerrainGrid::cacheCell(View* view, int x, int y)
    {
        osg::Vec2f center(x + 0.5f, y + 0.5f);
        static_cast<MyView*>(view)->mLoaded = buildTerrain(nullptr, 1.f, center);
    }

    osg::ref_ptr<osg::Node> TerrainGrid::buildTerrain(
        osg::Group* parent, float chunkSize, const osg::Vec2f& chunkCenter)
    {
        if (chunkSize * mNumSplits > 1.f)
        {
            // keep splitting
            osg::ref_ptr<osg::Group> group(new osg::Group);
            if (parent)
                parent->addChild(group);

            float newChunkSize = chunkSize / 2.f;
            buildTerrain(group, newChunkSize, chunkCenter + osg::Vec2f(newChunkSize / 2.f, newChunkSize / 2.f));
            buildTerrain(group, newChunkSize, chunkCenter + osg::Vec2f(newChunkSize / 2.f, -newChunkSize / 2.f));
            buildTerrain(group, newChunkSize, chunkCenter + osg::Vec2f(-newChunkSize / 2.f, newChunkSize / 2.f));
            buildTerrain(group, newChunkSize, chunkCenter + osg::Vec2f(-newChunkSize / 2.f, -newChunkSize / 2.f));
            return group;
        }
        else
        {
            osg::ref_ptr<osg::Node> node
                = mChunkManager->getChunk(chunkSize, chunkCenter, 0, 0, false, osg::Vec3f(), true);
            if (!node)
                return nullptr;

            const float cellWorldSize = mStorage->getCellWorldSize(mWorldspace);
            osg::ref_ptr<SceneUtil::PositionAttitudeTransform> pat = new SceneUtil::PositionAttitudeTransform;
            pat->setPosition(osg::Vec3f(chunkCenter.x() * cellWorldSize, chunkCenter.y() * cellWorldSize, 0.f));
            pat->addChild(node);
            if (parent)
                parent->addChild(pat);
            return pat;
        }
    }

    void TerrainGrid::loadCell(int x, int y)
    {
        if (mGrid.find(std::make_pair(x, y)) != mGrid.end())
            return; // already loaded

        osg::Vec2f center(x + 0.5f, y + 0.5f);
        osg::ref_ptr<osg::Node> terrainNode = buildTerrain(nullptr, 1.f, center);
        if (!terrainNode)
            return; // no terrain defined

        Terrain::World::loadCell(x, y);
        if (mBorderVisible && mCellBorder)
            mCellBorder->createCellBorderGeometry(x, y);

        mTerrainRoot->addChild(terrainNode);

        mGrid[std::make_pair(x, y)] = terrainNode;
    }

    void TerrainGrid::unloadCell(int x, int y)
    {
        CellBorder::CellGrid::iterator it = mGrid.find(std::make_pair(x, y));
        if (it == mGrid.end())
            return;

        Terrain::World::unloadCell(x, y);
        if (mBorderVisible && mCellBorder)
            mCellBorder->destroyCellBorderGeometry(x, y);

        osg::ref_ptr<osg::Node> terrainNode = it->second;
        mTerrainRoot->removeChild(terrainNode);

        mGrid.erase(it);
    }

    std::unique_ptr<View> TerrainGrid::createView()
    {
        return std::make_unique<MyView>();
    }

}
