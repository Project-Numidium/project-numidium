#include "worldscene.hpp"
#include <components/misc/vector.hpp>

#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/lightcommon.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include <cmath>
#include <numbers>
#include <utility>

namespace MWRender
{
    struct WorldScene::Entry
    {
        const MWWorld::CellStore* mCell;
        std::uint32_t mId;
        std::shared_ptr<SceneUtil::Placement> mNode;
        bool mConverted = false;
        VFS::Path::Normalized mModel;
        std::optional<Render::Light> mLight;
        std::string mLightRecord;
        Physics::Transform mPose{};
        float mScale = 0;
        bool mVisible = false;
        bool mActor = false;
    };

    WorldScene::WorldScene(InteriorPresenter& presenter, Resource::ResourceSystem& resources)
        : mPresenter(presenter)
        , mResources(resources)
        , mActorSource(std::make_shared<SceneUtil::PlacementSource>())
    {
    }

    WorldScene::~WorldScene() = default;

    void WorldScene::addCell(const MWWorld::CellStore* cell)
    {
        mCells.insert(cell);
        mDirty = true;
    }

    void WorldScene::removeCell(const MWWorld::CellStore* cell)
    {
        if (mCells.erase(cell))
        {
            mDirty = true;
            if (mCells.empty())
                mLayer.reset();
        }
        std::erase_if(mEntries, [cell](const auto& pair) { return pair.second->mCell == cell; });
    }

    void WorldScene::insert(const MWWorld::Ptr& ptr, const std::string& mesh, bool animated, bool allowLight)
    {
        auto entry = std::make_unique<Entry>();
        entry->mCell = ptr.getCell();
        entry->mNode = ptr.getRefData().placement();
        // Render-local identity also covers dropped items without a content file.
        entry->mId = ++mNextId;
        if (allowLight && ptr.getType() == ESM::Light::sRecordId)
            entry->mLight = SceneUtil::LightCommon(*ptr.get<ESM::Light>()->mBase);
        else if (allowLight && ptr.getType() == ESM4::Light::sRecordId)
            entry->mLight = SceneUtil::LightCommon(*ptr.get<ESM4::Light>()->mBase);
        else if (!animated && Misc::StringUtils::ciEndsWith(mesh, ".nif"))
        {
            entry->mModel = VFS::Path::Normalized(mesh);
            if (!mResources.getVFS()->exists(entry->mModel))
                return;
            // ObjectAnimation receives VFS paths, while Placement holds the record-relative model.
            const std::string_view path = entry->mModel.value();
            if (!path.starts_with("meshes/"))
                return;
            // Keep the gameplay transform for placement and identity, without instantiating a second visual model.
            if (ptr.getType() != ESM::Light::sRecordId && ptr.getType() != ESM4::Light::sRecordId
                && ptr.getClass().getEnchantment(ptr).empty())
            {
                try
                {
                    entry->mNode->setStaticModel(mResources.getNifFileManager()->getStaticModel(entry->mModel));
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Static model " << mesh << ": " << error.what();
                    entry->mActor = true; // Keep the resource manager's missing-model marker.
                }
            }
            entry->mModel = VFS::Path::Normalized(path.substr(7));
        }
        else if (animated || Misc::StringUtils::ciEndsWith(mesh, ".dae") || Misc::StringUtils::ciEndsWith(mesh, ".spt"))
            entry->mActor = true;
        else
            return;
        if (entry->mLight)
        {
            entry->mLightRecord = ptr.getCellRef().getRefId().serializeText();
            entry->mModel = VFS::Path::Normalized(mesh);
        }
        mEntries.emplace(ptr.mRef, std::move(entry));
        mDirty = true;
    }

    void WorldScene::insertActor(const MWWorld::Ptr& ptr)
    {
        auto entry = std::make_unique<Entry>();
        entry->mCell = ptr.getCell();
        entry->mNode = ptr.getRefData().placement();
        entry->mId = ++mNextId;
        entry->mActor = true;
        mEntries.emplace(ptr.mRef, std::move(entry));
    }

    void WorldScene::remove(const MWWorld::Ptr& ptr)
    {
        auto it = mEntries.find(ptr.mRef);
        if (it == mEntries.end())
            return;
        if (mLayer)
            mLayer->update(it->second->mId, false, it->second->mPose);
        mEntries.erase(it);
    }

    void WorldScene::move(const MWWorld::Ptr& old, const MWWorld::Ptr& current)
    {
        auto entry = mEntries.extract(old.mRef);
        if (entry.empty())
            return;
        entry.key() = current.mRef;
        entry.mapped()->mCell = current.getCell();
        entry.mapped()->mConverted = false;
        mEntries.insert(std::move(entry));
        mDirty = true;
    }

    void WorldScene::update(const Render::CameraView& view, const Render::Perspective& projection,
        const Render::Color& ambient, const Render::Color& sun, const Misc::Vec4f& direction, const Render::Color& fog,
        float fogStart, float fogEnd, const std::shared_ptr<SceneUtil::Placement>& player, ExteriorFrame exterior,
        unsigned mask)
    {
        const bool rebuild = std::exchange(mDirty, false);
        const auto* current = *mCells.begin();
        const bool outside = current->isExterior();
        constexpr float degrees = 180 / std::numbers::pi_v<float>;
        EsmLoader::Interior room{ ambient, sun, fog, fogStart, fogEnd,
            std::atan2(direction.x(), direction.y()) * degrees,
            std::atan2(direction.z(), std::hypot(direction.x(), direction.y())) * degrees, {} };
        if (rebuild)
        {
            EsmLoader::CellContent cell;
            cell.mCellName = current->getCell()->getNameId();
            for (const auto& [key, entry] : mEntries)
            {
                if (!mCells.contains(entry->mCell))
                    continue;
                // ObjectAnimation may have supplied a live native hierarchy after insertion.
                // It must not also be compiled into the static draw grid.
                if (!entry->mLight && entry->mNode->presentedModel())
                    entry->mActor = true;
                if (entry->mActor)
                    continue;
                if (entry->mLight)
                    room.mLights.push_back(
                        { entry->mId, {}, *entry->mLight, std::string(entry->mModel.value()), entry->mLightRecord });
                else
                    cell.mPlacements.push_back({ entry->mId, entry->mModel, {}, 1.f });
            }
            const std::string& pattern = Settings::shaders().mNormalMapPattern;
            if (!outside)
                mLayer.reset();
            const auto suffix
                = Settings::shaders().mAutoUseObjectNormalMaps ? std::string_view(pattern) : std::string_view{};
            if (mLayer)
                mLayer->updateGrid(mResources, cell, room, suffix);
            else
                mLayer = mPresenter.prepareInterior(mResources, cell, room, suffix);
            for (const auto& [key, entry] : mEntries)
                entry->mConverted = mLayer && mCells.contains(entry->mCell) && mLayer->hasModel(entry->mId);
            if (mLayer)
                mPresenter.showInterior(mLayer);
        }
        if (!mLayer)
            return;
        std::vector<SceneUtil::PlacementPtr> actors;
        if (player)
            actors.push_back(player);
        for (const auto& [key, entry] : mEntries)
        {
            if (!mCells.contains(entry->mCell))
                continue;
            if (entry->mActor)
            {
                actors.push_back(entry->mNode);
                continue;
            }
            if (entry->mLight || !entry->mConverted)
                actors.push_back(entry->mNode);
            const auto& node = *entry->mNode;
            const auto& p = node.getPosition();
            const auto& q = node.getAttitude();
            const Physics::Transform pose{ { p.x(), p.y(), p.z() },
                { static_cast<float>(q.x()), static_cast<float>(q.y()), static_cast<float>(q.z()),
                    static_cast<float>(q.w()) } };
            const float scale = node.getScale().x();
            const bool enabled = (node.getNodeMask() & mask) != 0;
            if (rebuild || entry->mPose != pose || entry->mScale != scale || entry->mVisible != enabled)
            {
                entry->mPose = pose;
                entry->mScale = scale;
                entry->mVisible = enabled;
                mLayer->update(entry->mId, enabled, pose, scale);
            }
        }
        mActorSource->setRoots(actors, mask);
        mLayer->setActors(mActorSource);
        // Interior pools and open-roof cells also need the environment passes.
        if (!outside)
            exterior.mTerrain = nullptr;
        mLayer->setExterior(mask, exterior, room);
        mLayer->setCamera(view, projection);
    }
}
