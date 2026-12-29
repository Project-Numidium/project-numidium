#include "groundcover.hpp"
#include <components/misc/bounds.hpp>

#include <span>

#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadland.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/settings/values.hpp>

#include "../mwworld/groundcoverstore.hpp"

#include "vismask.hpp"

namespace MWRender
{
    namespace
    {
        class DensityCalculator
        {
        public:
            DensityCalculator(float density)
                : mDensity(density)
            {
            }

            bool isInstanceEnabled()
            {
                if (mDensity >= 1.f)
                    return true;

                mCurrentGroundcover += mDensity;
                if (mCurrentGroundcover < 1.f)
                    return false;

                mCurrentGroundcover -= 1.f;

                return true;
            }
            void reset() { mCurrentGroundcover = 0.f; }

        private:
            float mCurrentGroundcover = 0.f;
            float mDensity = 0.f;
        };

        inline bool isInChunkBorders(ESM::CellRef& ref, Misc::Vec2f& minBound, Misc::Vec2f& maxBound)
        {
            Misc::Vec2f size = maxBound - minBound;
            if (size.x() >= 1 && size.y() >= 1)
                return true;

            Misc::Vec3f pos = ref.mPos.asVec3();
            Misc::Vec3f cellPos = pos / ESM::Land::REAL_SIZE;
            if ((minBound.x() > std::floor(minBound.x()) && cellPos.x() < minBound.x())
                || (minBound.y() > std::floor(minBound.y()) && cellPos.y() < minBound.y())
                || (maxBound.x() < std::ceil(maxBound.x()) && cellPos.x() >= maxBound.x())
                || (maxBound.y() < std::ceil(maxBound.y()) && cellPos.y() >= maxBound.y()))
                return false;

            return true;
        }
    }

    Terrain::ObjectPagePtr Groundcover::getChunk(float size, const Misc::Vec2f& center, unsigned char lod,
        unsigned int lodFlags, bool activeGrid, const Misc::Vec3f& viewPoint)
    {
        if (lod > getMaxLodLevel())
            return nullptr;
        GroundcoverChunkId id = std::make_tuple(center, size);
        Terrain::ObjectPagePtr obj = mCache->getRefFromObjectCache(id);
        if (obj)
            return obj;
        else
        {
            InstanceMap instances;
            collectInstances(instances, size, center);
            Terrain::ObjectPagePtr node = createChunk(instances, center);
            mCache->addEntryToObjectCache(id, node);
            return node;
        }
    }

    Groundcover::Groundcover(
        Resource::SceneManager* sceneManager, float density, float viewDistance, const MWWorld::GroundcoverStore& store)
        : Resource::GenericResourceManager<GroundcoverChunkId, Terrain::ObjectPagePtr>(
            nullptr, Settings::cells().mCacheExpiryDelay)
        , mSceneManager(sceneManager)
        , mDensity(density)
        , mGroundcoverStore(store)
    {
        setViewDistance(viewDistance);
    }

    Groundcover::~Groundcover() = default;

    void Groundcover::collectInstances(InstanceMap& instances, float size, const Misc::Vec2f& center)
    {
        if (mDensity <= 0.f)
            return;

        Misc::Vec2f minBound = (center - Misc::Vec2f(size / 2.f, size / 2.f));
        Misc::Vec2f maxBound = (center + Misc::Vec2f(size / 2.f, size / 2.f));
        DensityCalculator calculator(mDensity);
        ESM::ReadersCache readers;
        Misc::Vec2i startCell = Misc::Vec2i(static_cast<int>(std::floor(center.x() - size / 2.f)),
            static_cast<int>(std::floor(center.y() - size / 2.f)));
        for (int cellX = startCell.x(); cellX < startCell.x() + size; ++cellX)
        {
            for (int cellY = startCell.y(); cellY < startCell.y() + size; ++cellY)
            {
                ESM::Cell cell;
                mGroundcoverStore.initCell(cell, cellX, cellY);
                if (cell.mContextList.empty())
                    continue;

                calculator.reset();
                std::map<ESM::RefNum, ESM::CellRef> refs;
                for (size_t i = 0; i < cell.mContextList.size(); ++i)
                {
                    const std::size_t index = static_cast<std::size_t>(cell.mContextList[i].index);
                    const ESM::ReadersCache::BusyItem reader = readers.get(index);
                    cell.restore(*reader, i);
                    ESM::CellRef ref;
                    bool deleted = false;
                    while (cell.getNextRef(*reader, ref, deleted))
                    {
                        if (!deleted && refs.find(ref.mRefNum) == refs.end() && !calculator.isInstanceEnabled())
                            deleted = true;
                        if (!deleted && !isInChunkBorders(ref, minBound, maxBound))
                            deleted = true;

                        if (deleted)
                        {
                            refs.erase(ref.mRefNum);
                            continue;
                        }
                        refs[ref.mRefNum] = std::move(ref);
                    }
                }

                for (auto& [refNum, cellRef] : refs)
                {
                    const VFS::Path::NormalizedView model = mGroundcoverStore.getGroundcoverModel(cellRef.mRefID);
                    if (model.empty())
                        continue;
                    auto it = instances.find(model);
                    if (it == instances.end())
                        it = instances.emplace_hint(it, VFS::Path::Normalized(model), std::vector<GroundcoverEntry>());
                    it->second.emplace_back(std::move(cellRef));
                }
            }
        }
    }

    Terrain::ObjectPagePtr Groundcover::createChunk(InstanceMap& instances, const Misc::Vec2f& center)
    {
        auto page = std::make_shared<Terrain::ObjectPage>();
        page->mRoot = std::make_shared<SceneUtil::Placement>();
        page->mRoot->setNodeMask(Mask_Groundcover);
        const Misc::Vec3f origin = Misc::Vec3f(center.x(), center.y(), 0) * ESM::Land::REAL_SIZE;
        page->mRoot->setPosition(origin);
        for (const auto& [path, entries] : instances)
        {
            auto model = mSceneManager->getSceneModel(path)->instantiate();
            Misc::Boundsf total;
            for (auto& node : model->mScene.mNodes)
            {
                if (!node.mMesh)
                    continue;
                auto mesh = std::make_shared<Render::Mesh>(*node.mMesh);
                mesh->mOrigins.clear();
                mesh->mAxes.clear();
                Misc::Boundsf box;
                const float radius = static_cast<float>(glm::length(mesh->mBounds.mCenter) + mesh->mBounds.mRadius);
                for (const auto& entry : entries)
                {
                    const auto pos = entry.mPos.asVec3() - origin;
                    const auto rotation = entry.mPos.asRotationVec3();
                    mesh->mOrigins.emplace_back(pos.x(), pos.y(), pos.z(), entry.mScale);
                    mesh->mAxes.emplace_back(rotation.x(), rotation.y(), rotation.z());
                    // Include the displacement from wind animation.
                    box.expandSphere(pos, radius * entry.mScale * 1.1f);
                }
                total.expandBy(box);
                const auto c = box.center();
                mesh->mBounds = { { c.x(), c.y(), c.z() }, box.radius() };
                node.mMesh = mesh;
                if (!node.mSurface)
                    node.mSurface = std::make_unique<Render::Surface>();
                node.mSurface->mTest = 6;
                node.mSurface->mCutoff = 128.f / 255.f;
                node.mSurface->mBlend = false;
            }
            if (!total.valid())
                continue;
            model->mMin = { total.xMin(), total.yMin(), total.zMin() };
            model->mMax = { total.xMax(), total.yMax(), total.zMax() };
            auto placement = std::make_shared<SceneUtil::Placement>();
            placement->setStaticModel(model, true);
            page->mRoot->addChild(placement);
        }
        return page;
    }


    void Groundcover::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Groundcover Chunk", frameNumber, mCache->getStats(), *stats);
    }
}
