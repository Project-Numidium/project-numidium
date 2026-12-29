#include "objectpaging.hpp"
#include <components/misc/bounds.hpp>
#include <components/misc/rotation.hpp>

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <vector>

#include <components/esm/gameformat.hpp>
#include <components/esm/path.hpp>
#include <components/esm3/esmreader.hpp>
#include <components/esm3/loadacti.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esm3/loadcont.hpp>
#include <components/esm3/loaddoor.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/esm3/readerscache.hpp>
#include <components/esm4/loadacti.hpp>
#include <components/esm4/loadcont.hpp>
#include <components/esm4/loaddoor.hpp>
#include <components/esm4/loadfurn.hpp>
#include <components/esm4/loadstat.hpp>
#include <components/esm4/loadtree.hpp>
#include <components/esm4/loadwrld.hpp>
#include <components/esm4/model.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/rng.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include "apps/numidium/mwbase/environment.hpp"
#include "apps/numidium/mwbase/world.hpp"
#include "apps/numidium/mwclass/esm4base.hpp"
#include "apps/numidium/mwworld/class.hpp"
#include "apps/numidium/mwworld/esmstore.hpp"

#include "vismask.hpp"

namespace MWRender
{

    namespace
    {
        constexpr float sLargeRefLODGridDistance = 5.5f;

        bool typeFilter(int type, bool far)
        {
            switch (type)
            {
                case ESM::REC_STAT:
                case ESM::REC_ACTI:
                case ESM::REC_DOOR:
                case ESM::REC_STAT4:
                case ESM::REC_DOOR4:
                case ESM::REC_TREE4:
                    return true;
                case ESM::REC_CONT:
                case ESM::REC_ACTI4:
                case ESM::REC_CONT4:
                case ESM::REC_FURN4:
                    return !far;

                default:
                    return false;
            }
        }

        VFS::Path::Normalized getDistantModel(int type, ESM::RefId id, const ESM::GameFormat gameFormat,
            const MWWorld::ESMStore& store, const VFS::Path::Normalized& model, unsigned char lod,
            const VFS::Manager& vfs)
        {
            // Use name patterns to guess the LOD mesh's name
            if (gameFormat < ESM::GameFormat::TES5) // TODO: better TES4-FNV handling
                return Misc::ResourceHelpers::getLODMeshName(gameFormat, model, vfs, lod);

            if (type == ESM::REC_TREE4 && gameFormat == ESM::GameFormat::TES5)
            {
                // TODO: Replace with LODs from .btt files
                std::string path(model.value());
                if (const std::size_t pos = Misc::findExtension(path); pos != std::string::npos)
                {
                    path.insert(pos, "_lod_flat");
                    VFS::Path::Normalized flat(std::move(path));
                    if (vfs.exists(flat))
                        return flat;
                }
                return model;
            }

            // Use mesh paths and flags directly from the record
            if (type == ESM::REC_STAT4)
            {
                const ESM4::Static* record = store.get<ESM4::Static>().searchStatic(id);
                if (record != nullptr && record->isFlaggedHasDistantLOD())
                {
                    // mLOD starts at 4 cells, so subtracting 2 from the lod level maps it to the correct indexes
                    const int last = static_cast<int>(record->mLOD.size()) - 1;
                    const int target = std::min(static_cast<int>(lod) - 2, last);

                    // Find the first LOD level more or as-detailed as the target
                    for (int level = target; level >= 0; --level)
                    {
                        if (record->mLOD[level].empty())
                            continue;
                        VFS::Path::Normalized path
                            = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(record->mLOD[level]));
                        if (vfs.exists(path))
                            return path;
                    }
                    return model;
                }
            }
            return {};
        }

        template <typename Record>
        VFS::Path::Normalized getEsm4Model(const Record& record)
        {
            if (record == nullptr)
                return {};
            if (MWClass::ESM4Impl::isFlaggedMarker(*record) && !MWClass::ESM4Impl::isFlaggedHasDistantLOD(*record))
                return {};
            // TODO: There should be a better way to hide unflagged markers
            if (ESM4::isMarkerModel(record->mModel.getOriginal()))
                return {};
            return record->mModel.getNormalized();
        }

        VFS::Path::Normalized getModel(int type, ESM::RefId id, const MWWorld::ESMStore& store)
        {
            switch (type)
            {
                case ESM::REC_STAT:
                    return store.get<ESM::Static>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_ACTI:
                    return store.get<ESM::Activator>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_DOOR:
                    return store.get<ESM::Door>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_CONT:
                    return store.get<ESM::Container>().searchStatic(id)->mModel.getNormalized();
                case ESM::REC_STAT4:
                    return getEsm4Model(store.get<ESM4::Static>().searchStatic(id));
                case ESM::REC_DOOR4:
                    return getEsm4Model(store.get<ESM4::Door>().searchStatic(id));
                case ESM::REC_TREE4:
                    return getEsm4Model(store.get<ESM4::Tree>().searchStatic(id));
                case ESM::REC_ACTI4:
                    return getEsm4Model(store.get<ESM4::Activator>().searchStatic(id));
                case ESM::REC_CONT4:
                    return getEsm4Model(store.get<ESM4::Container>().searchStatic(id));
                case ESM::REC_FURN4:
                    return getEsm4Model(store.get<ESM4::Furniture>().searchStatic(id));
                default:
                    return {};
            }
        }
    }

    Terrain::ObjectPagePtr ObjectPaging::getChunk(float size, const Misc::Vec2f& center, unsigned char /*lod*/,
        unsigned int lodFlags, bool activeGrid, const Misc::Vec3f& viewPoint)
    {
        if (!mEnabled || (activeGrid && !mActiveGrid))
            return nullptr;

        const ChunkId id = std::make_tuple(center, size, activeGrid);

        if (const Terrain::ObjectPagePtr obj = mCache->getRefFromObjectCache(id))
            return obj;

        const unsigned char lod = static_cast<unsigned char>(lodFlags >> (4 * 4));
        Terrain::ObjectPagePtr node = createChunk(size, center, activeGrid, viewPoint, lod);
        mCache->addEntryToObjectCache(id, node);
        return node;
    }

    ObjectPaging::ObjectPaging(Resource::SceneManager* sceneManager, ESM::RefId worldspace)
        : Resource::GenericResourceManager<ChunkId, Terrain::ObjectPagePtr>(
            nullptr, Settings::cells().mCacheExpiryDelay)
        , Terrain::QuadTreeWorld::ChunkManager(worldspace)
        , mSceneManager(sceneManager)
        , mMinSizeMergeFactor(Settings::terrain().mObjectPagingMinSizeMergeFactor)
        , mRefTrackerLocked(false)
    {
    }

    namespace
    {
        struct PagedCellRef
        {
            ESM::RefId mRefId;
            ESM::RefNum mRefNum;
            Misc::Vec3f mPosition;
            Misc::Vec3f mRotation;
            Misc::Vec3f mScale;
            // TES5, FO4
            bool mHasFullLOD = false;
            bool mIsLargeRef = false;

            // For the bound and LOD distances
            float getMaxScale() const { return std::max(mScale.x(), std::max(mScale.y(), mScale.z())); }
        };

        Misc::Rotation makeAttitude(const Misc::Vec3f& rotation)
        {
            return Misc::Rotation(rotation.z(), Misc::Vec3f(0, 0, -1))
                * Misc::Rotation(rotation.y(), Misc::Vec3f(0, -1, 0))
                * Misc::Rotation(rotation.x(), Misc::Vec3f(-1, 0, 0));
        }

        PagedCellRef makePagedCellRef(const ESM::CellRef& value)
        {
            return PagedCellRef{
                .mRefId = value.mRefID,
                .mRefNum = value.mRefNum,
                .mPosition = value.mPos.asVec3(),
                .mRotation = value.mPos.asRotationVec3(),
                .mScale = Misc::Vec3f(value.mScale, value.mScale, value.mScale),
            };
        }

        PagedCellRef makePagedCellRef(const ESM4::Reference& value)
        {
            return PagedCellRef{
                .mRefId = value.mBaseObj,
                .mRefNum = value.mId,
                .mPosition = value.mPos.asVec3(),
                .mRotation = value.mPos.asRotationVec3(),
                .mScale = Misc::Vec3f(value.mScale, value.mScale, value.mScale),
                .mHasFullLOD = value.isFlaggedHasFullLOD(),
            };
        }

        std::map<ESM::RefNum, PagedCellRef> collectESM3References(
            float size, const Misc::Vec2i& startCell, const MWWorld::ESMStore& store)
        {
            std::map<ESM::RefNum, PagedCellRef> refs;
            ESM::ReadersCache readers;
            for (int cellX = startCell.x(); cellX < startCell.x() + size; ++cellX)
            {
                for (int cellY = startCell.y(); cellY < startCell.y() + size; ++cellY)
                {
                    const ESM::Cell* cell = store.get<ESM::Cell>().searchStatic(cellX, cellY);
                    if (!cell)
                        continue;
                    for (size_t i = 0; i < cell->mContextList.size(); ++i)
                    {
                        try
                        {
                            const std::size_t index = static_cast<std::size_t>(cell->mContextList[i].index);
                            const ESM::ReadersCache::BusyItem reader = readers.get(index);
                            cell->restore(*reader, i);
                            ESM::CellRef ref;
                            ESM::MovedCellRef cMRef;
                            bool deleted = false;
                            bool moved = false;
                            while (ESM::Cell::getNextRef(
                                *reader, ref, deleted, cMRef, moved, ESM::Cell::GetNextRefMode::LoadOnlyNotMoved))
                            {
                                if (moved)
                                    continue;

                                if (std::find(cell->mMovedRefs.begin(), cell->mMovedRefs.end(), ref.mRefNum)
                                    != cell->mMovedRefs.end())
                                    continue;

                                int type = store.findStatic(ref.mRefID);
                                if (!typeFilter(type, size >= 2))
                                    continue;
                                if (deleted)
                                {
                                    refs.erase(ref.mRefNum);
                                    continue;
                                }
                                refs.insert_or_assign(ref.mRefNum, makePagedCellRef(ref));
                            }
                        }
                        catch (const std::exception& e)
                        {
                            Log(Debug::Warning) << "Failed to collect references from cell \"" << cell->getDescription()
                                                << "\": " << e.what();
                            continue;
                        }
                    }
                    for (const auto& [ref, deleted] : cell->mLeasedRefs)
                    {
                        if (deleted)
                        {
                            refs.erase(ref.mRefNum);
                            continue;
                        }
                        int type = store.findStatic(ref.mRefID);
                        if (!typeFilter(type, size >= 2))
                            continue;
                        refs.insert_or_assign(ref.mRefNum, makePagedCellRef(ref));
                    }
                }
            }
            return refs;
        }

        std::map<ESM::RefNum, PagedCellRef> collectESM4References(
            float size, const Misc::Vec2i& startCell, ESM::RefId worldspace)
        {
            std::map<ESM::RefNum, PagedCellRef> refs;
            const auto& store = MWBase::Environment::get().getWorld()->getStore();
            const ESM4::World* world = store.get<ESM4::World>().search(worldspace);
            for (int cellX = startCell.x(); cellX < startCell.x() + size; ++cellX)
            {
                for (int cellY = startCell.y(); cellY < startCell.y() + size; ++cellY)
                {
                    const ESM4::Cell* cell
                        = store.get<ESM4::Cell>().searchExterior(ESM::ExteriorCellLocation(cellX, cellY, worldspace));
                    if (!cell)
                        continue;
                    for (const ESM4::Reference* ref4 : store.get<ESM4::Reference>().getByCell(cell->mId))
                    {
                        if (ref4->mFlags & (ESM4::Rec_Disabled | ESM4::Rec_Deleted) || ref4->mIsImposter)
                            continue;
                        int type = store.findStatic(ref4->mBaseObj);
                        if (!typeFilter(type, size >= 2))
                            continue;
                        if (!ref4->mEsp.parent.isZeroOrUnset())
                        {
                            const ESM4::Reference* parentRef
                                = store.get<ESM4::Reference>().searchStatic(ref4->mEsp.parent);
                            if (parentRef)
                            {
                                bool parentDisabled = parentRef->mFlags & ESM4::Rec_Disabled;
                                bool inversed = ref4->mEsp.flags & ESM4::EnableParent::Flag_Inversed;
                                if (parentDisabled != inversed)
                                    continue;
                            }
                        }
                        PagedCellRef pagedRef = makePagedCellRef(*ref4);
                        if (type == ESM::REC_TREE4)
                        {
                            pagedRef.mScale = Misc::componentMultiply(pagedRef.mScale,
                                MWClass::ESM4Impl::getTreeModelScale(*store.get<ESM4::Tree>().find(ref4->mBaseObj)));
                        }
                        pagedRef.mIsLargeRef = world != nullptr
                            && std::binary_search(
                                world->mLargeReferences.begin(), world->mLargeReferences.end(), ref4->mId);
                        refs.insert_or_assign(ref4->mId, pagedRef);
                    }
                }
            }
            return refs;
        }
    }

    Terrain::ObjectPagePtr ObjectPaging::createChunk(
        float size, const Misc::Vec2f& center, bool activeGrid, const Misc::Vec3f& viewPoint, unsigned char lod)
    {
        const Misc::Vec2i startCell(static_cast<int>(std::floor(center.x() - size / 2.f)),
            static_cast<int>(std::floor(center.y() - size / 2.f)));
        const MWBase::World& world = *MWBase::Environment::get().getWorld();
        const MWWorld::ESMStore& store = world.getStore();

        std::map<ESM::RefNum, PagedCellRef> refs;

        if (mWorldspace == ESM::Cell::sDefaultWorldspaceId)
        {
            refs = collectESM3References(size, startCell, store);
        }
        else
        {
            refs = collectESM4References(size, startCell, mWorldspace);
        }

        if (activeGrid && !refs.empty())
        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            const std::set<ESM::RefNum>& blacklist = getRefTracker().mBlacklist;
            if (blacklist.size() < refs.size())
            {
                for (ESM::RefNum ref : blacklist)
                    refs.erase(ref);
            }
            else
            {
                std::erase_if(refs, [&](const auto& ref) { return blacklist.contains(ref.first); });
            }
        }

        const Misc::Vec2f minBound = (center - Misc::Vec2f(size / 2.f, size / 2.f));
        const Misc::Vec2f maxBound = (center + Misc::Vec2f(size / 2.f, size / 2.f));
        const Misc::Vec2i floorMinBound(
            static_cast<int>(std::floor(minBound.x())), static_cast<int>(std::floor(minBound.y())));
        const Misc::Vec2i ceilMaxBound(
            static_cast<int>(std::ceil(maxBound.x())), static_cast<int>(std::ceil(maxBound.y())));
        auto page = std::make_shared<Terrain::ObjectPage>();
        page->mRoot = std::make_shared<SceneUtil::Placement>();
        page->mRoot->setNodeMask(Mask_Static);
        std::map<std::shared_ptr<const Resource::SceneModel>, std::vector<const PagedCellRef*>> billboards;

        const int cellSize = getCellSize(mWorldspace);
        const float smallestDistanceToChunk = (size > 1 / 8.f) ? (size * cellSize) : 0.f;
        const float minSize = mMinSizeMergeFactor ? mMinSize * mMinSizeMergeFactor : mMinSize;
        for (const auto& [refNum, ref] : refs)
        {
            if (size < 1.f)
            {
                const Misc::Vec3f cellPos = ref.mPosition / static_cast<float>(cellSize);
                if ((minBound.x() > floorMinBound.x() && cellPos.x() < minBound.x())
                    || (minBound.y() > floorMinBound.y() && cellPos.y() < minBound.y())
                    || (maxBound.x() < ceilMaxBound.x() && cellPos.x() >= maxBound.x())
                    || (maxBound.y() < ceilMaxBound.y() && cellPos.y() >= maxBound.y()))
                    continue;
            }

            const float dSqr = (viewPoint - ref.mPosition).length2();
            if (!activeGrid)
            {
                std::lock_guard<std::mutex> lock(mSizeCacheMutex);
                SizeCache::iterator found = mSizeCache.find(refNum);
                if (found != mSizeCache.end() && found->second < dSqr * minSize * minSize)
                    continue;
            }

            if (Misc::ResourceHelpers::isHiddenMarker(ref.mRefId))
                continue;

            const int type = store.findStatic(ref.mRefId);
            // The mechanics controller requests a live animation at insertion, even
            // for a currently static mesh. Paging it first would immediately evict
            // its chunk and invalidate every terrain view for each such reference.
            if (activeGrid && MWWorld::Class::get(type).useAnim())
                continue;
            VFS::Path::Normalized model = getModel(type, ref.mRefId, store);
            if (model.empty())
                continue;

            bool isLODMarker = false;
            if (type == ESM::REC_STAT4)
            {
                // FIXME: LOD markers should be hidden again when we start reading .bto files
                const ESM4::Static* stat = store.get<ESM4::Static>().searchStatic(ref.mRefId);
                isLODMarker = stat->isFlaggedMarker() && stat->isFlaggedHasDistantLOD();
            }
            if (activeGrid && isLODMarker)
                continue;

            model = Misc::ResourceHelpers::correctMeshPath(model);

            if (activeGrid && type != ESM::REC_STAT && type != ESM::REC_STAT4)
            {
                model = Misc::ResourceHelpers::correctActorModelPath(model, mSceneManager->getVFS());
                constexpr VFS::Path::ExtensionView nif("nif");
                if (model.extension() == nif)
                {
                    VFS::Path::Normalized kfname = model;
                    constexpr VFS::Path::ExtensionView kf("kf");
                    kfname.changeExtension(kf);
                    if (mSceneManager->getVFS()->exists(kfname))
                        continue;
                }
            }

            if (!activeGrid)
            {
                const VFS::Manager& vfs = *mSceneManager->getVFS();
                const ESM::GameFormat gameFormat = world.getGameFormats()[refNum.mContentFile];
                const bool useRecordLOD = gameFormat >= ESM::GameFormat::TES5;

                const bool isNearLargeRef
                    = ref.mIsLargeRef && smallestDistanceToChunk <= sLargeRefLODGridDistance * cellSize;
                const bool useFullModel = useRecordLOD && !isLODMarker && (ref.mHasFullLOD || isNearLargeRef);

                if (!useFullModel)
                {
                    std::lock_guard<std::mutex> lock(mLODNameCacheMutex);
                    LODNameCacheKey key;
                    if (useRecordLOD)
                        key = { ref.mRefId.toString(), lod }; // two records can share a model, with different LODs
                    else
                        key = { model, lod };

                    LODNameCache::const_iterator found = mLODNameCache.lower_bound(key);
                    if (found != mLODNameCache.end() && found->first == key)
                        model = found->second;
                    else
                        model = mLODNameCache
                                    .emplace_hint(found, std::move(key),
                                        getDistantModel(type, ref.mRefId, gameFormat, store, model, lod, vfs))
                                    ->second;
                    if (model.empty())
                        continue;
                }
            }

            const auto source = mSceneManager->getSceneModel(model);
            if (activeGrid)
            {
                // Stateful switches, animation and skinning must keep a live owner.
                if (source->animated() || source->requiresRig() || !source->mSwitches.empty())
                    continue;
                page->mReferences.push_back(refNum);
            }

            {
                std::lock_guard<std::mutex> lock(mRefTrackerMutex);
                if (getRefTracker().mDisabled.count(refNum))
                    continue;
            }

            const auto extent = source->mMax - source->mMin;
            const float radius2
                = static_cast<float>(.25 * glm::dot(extent, extent)) * ref.getMaxScale() * ref.getMaxScale();
            if (radius2 < dSqr * minSize * minSize && !activeGrid)
            {
                std::lock_guard<std::mutex> lock(mSizeCacheMutex);
                mSizeCache[refNum] = radius2;
                continue;
            }
            auto placement = std::make_shared<SceneUtil::Placement>();
            placement->setPosition(ref.mPosition);
            placement->setScale(ref.mScale);
            placement->setAttitude(makeAttitude(ref.mRotation));
            placement->setStaticModel(source, true);
            if (activeGrid)
                page->mPickable.emplace_back(refNum, placement);
            if (source->mBillboard)
                billboards[source].push_back(&ref);
            else
                page->mRoot->addChild(placement);
        }

        const Misc::Vec3f origin = Misc::Vec3f(center.x(), center.y(), 0) * static_cast<float>(cellSize);
        for (const auto& [source, instances] : billboards)
        {
            auto model = source->instantiate();
            auto& node = model->mScene.mNodes.front();
            auto mesh = std::make_shared<Render::Mesh>(*node.mMesh);
            mesh->mOrigins.clear();
            mesh->mAxes.clear();
            Misc::Boundsf box;
            for (const auto* ref : instances)
            {
                const auto position = ref->mPosition - origin;
                const auto up = makeAttitude(ref->mRotation) * Misc::Vec3f(0, 0, ref->mScale.z());
                mesh->mOrigins.emplace_back(position.x(), position.y(), position.z(), ref->mScale.x());
                mesh->mAxes.emplace_back(up.x(), up.y(), up.z());
                box.expandSphere(position + up * .5f, ref->getMaxScale());
            }
            const auto c = box.center();
            mesh->mBounds = { { c.x(), c.y(), c.z() }, box.radius() };
            node.mMesh = mesh;
            model->mMin = { box.xMin(), box.yMin(), box.zMin() };
            model->mMax = { box.xMax(), box.yMax(), box.zMax() };
            auto placement = std::make_shared<SceneUtil::Placement>();
            placement->setPosition(origin);
            placement->setStaticModel(model, true);
            page->mRoot->addChild(placement);
        }
        return page;
    }


    namespace
    {
        Misc::Vec2f clampToCell(const Misc::Vec3f& cellPos, const Misc::Vec2i& cell)
        {
            return Misc::Vec2f(std::clamp(cellPos.x(), static_cast<float>(cell.x()), cell.x() + 1.f),
                std::clamp(cellPos.y(), static_cast<float>(cell.y()), cell.y() + 1.f));
        }

        class CollectIntersecting
        {
        public:
            explicit CollectIntersecting(
                bool activeGridOnly, const Misc::Vec3f& position, const Misc::Vec2i& cell, ESM::RefId worldspace)
                : mActiveGridOnly(activeGridOnly)
                , mPosition(clampToCell(position / static_cast<float>(getCellSize(worldspace)), cell))
            {
            }

            void operator()(const ChunkId& id, const Terrain::ObjectPage* /*obj*/)
            {
                if (mActiveGridOnly && !std::get<2>(id))
                    return;
                if (intersects(id))
                    mCollected.push_back(id);
            }

            const std::vector<ChunkId>& getCollected() const { return mCollected; }

        private:
            bool intersects(ChunkId id) const
            {
                const Misc::Vec2f center = std::get<0>(id);
                const float halfSize = std::get<1>(id) / 2;
                return mPosition.x() >= center.x() - halfSize && mPosition.y() >= center.y() - halfSize
                    && mPosition.x() <= center.x() + halfSize && mPosition.y() <= center.y() + halfSize;
            }

            bool mActiveGridOnly;
            Misc::Vec2f mPosition;
            std::vector<ChunkId> mCollected;
        };
    }

    bool ObjectPaging::enableObject(
        int type, ESM::RefNum refnum, const Misc::Vec3f& pos, const Misc::Vec2i& cell, bool enabled)
    {
        if (!typeFilter(type, false))
            return false;

        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            if (enabled && !getWritableRefTracker().mDisabled.erase(refnum))
                return false;
            if (!enabled && !getWritableRefTracker().mDisabled.insert(refnum).second)
                return false;
            if (mRefTrackerLocked)
                return false;
        }

        CollectIntersecting ccf(false, pos, cell, mWorldspace);
        mCache->call(ccf);
        if (ccf.getCollected().empty())
            return false;
        for (const ChunkId& chunk : ccf.getCollected())
            mCache->removeFromObjectCache(chunk);
        return true;
    }

    bool ObjectPaging::blacklistObject(int type, ESM::RefNum refnum, const Misc::Vec3f& pos, const Misc::Vec2i& cell)
    {
        if (!typeFilter(type, false))
            return false;

        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            if (!getWritableRefTracker().mBlacklist.insert(refnum).second)
                return false;
            if (mRefTrackerLocked)
                return false;
        }

        CollectIntersecting ccf(true, pos, cell, mWorldspace);
        mCache->call(ccf);
        if (ccf.getCollected().empty())
            return false;
        for (const ChunkId& chunk : ccf.getCollected())
            mCache->removeFromObjectCache(chunk);
        return true;
    }

    void ObjectPaging::configure(bool enabled, bool activeGrid, float minSize)
    {
        if (mEnabled == enabled && mActiveGrid == activeGrid && mMinSize == minSize)
            return;

        // Minimum size only affects distant meshes. Active-grid changes only affect nearby batches.
        if (!enabled)
            mCache->clear();
        else
        {
            std::vector<ChunkId> invalid;
            mCache->call([&](const ChunkId& id, const Terrain::ObjectPage*) {
                if (std::get<2>(id) ? !activeGrid : minSize != mMinSize)
                    invalid.push_back(id);
            });
            for (const auto& id : invalid)
                mCache->removeFromObjectCache(id);
        }
        mEnabled = enabled;
        mActiveGrid = activeGrid;
        mMinSize = minSize;
    }

    void ObjectPaging::clear()
    {
        std::lock_guard<std::mutex> lock(mRefTrackerMutex);
        mRefTrackerNew.mDisabled.clear();
        mRefTrackerNew.mBlacklist.clear();
        mRefTrackerLocked = true;
    }

    bool ObjectPaging::unlockCache()
    {
        if (!mRefTrackerLocked)
            return false;
        {
            std::lock_guard<std::mutex> lock(mRefTrackerMutex);
            mRefTrackerLocked = false;
            if (mRefTracker == mRefTrackerNew)
                return false;
            else
                mRefTracker = mRefTrackerNew;
        }
        mCache->clear();
        return true;
    }

    namespace
    {
        struct GetRefnumsFunctor
        {
            GetRefnumsFunctor(std::vector<ESM::RefNum>& output)
                : mOutput(output)
            {
            }
            void operator()(MWRender::ChunkId chunkId, const Terrain::ObjectPage* obj)
            {
                if (!std::get<2>(chunkId))
                    return;
                const Misc::Vec2f& center = std::get<0>(chunkId);
                const bool activeGrid = (center.x() > mActiveGrid.x() && center.y() > mActiveGrid.y()
                    && center.x() < mActiveGrid.z() && center.y() < mActiveGrid.w());
                if (!activeGrid)
                    return;

                mOutput.insert(mOutput.end(), obj->mReferences.begin(), obj->mReferences.end());
            }
            Misc::Vec4i mActiveGrid;
            std::vector<ESM::RefNum>& mOutput;
        };
    }

    void ObjectPaging::getPagedRefnums(const Misc::Vec4i& activeGrid, std::vector<ESM::RefNum>& out)
    {
        GetRefnumsFunctor grf(out);
        grf.mActiveGrid = activeGrid;
        mCache->call(grf);
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

    void ObjectPaging::reportStats(unsigned int frameNumber, Misc::FrameStats* stats) const
    {
        Resource::reportStats("Object Chunk", frameNumber, mCache->getStats(), *stats);
    }

}
