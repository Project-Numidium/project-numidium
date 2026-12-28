#include "worldscene.hpp"

#include "../mwworld/cellstore.hpp"

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/esmloader/interior.hpp>
#include <components/esmloader/worldcontent.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/lightcommon.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include <osgUtil/CullVisitor>

#include <cmath>
#include <cstdlib>
#include <numbers>
#include <utility>

namespace MWRender
{
    namespace
    {
        // Skip the converted model only for the main view. Map and reflection
        // cameras, intersections and the update visitor still see the original.
        struct AuxiliaryViews final : osg::NodeCallback
        {
            osg::Camera& mCamera;
            bool mConverted = false;

            explicit AuxiliaryViews(osg::Camera& camera)
                : mCamera(camera)
            {
            }

            void operator()(osg::Node* node, osg::NodeVisitor* visitor) override
            {
                auto* cull = visitor->asCullVisitor();
                if (!mConverted || !cull || cull->getCurrentCamera() != &mCamera)
                    traverse(node, visitor);
            }
        };
    }

    struct WorldScene::Entry
    {
        const MWWorld::CellStore* mCell;
        std::uint32_t mId;
        osg::ref_ptr<SceneUtil::PositionAttitudeTransform> mNode;
        osg::ref_ptr<AuxiliaryViews> mFilter;
        VFS::Path::Normalized mModel;
        std::optional<Render::Light> mLight;
        Physics::Transform mPose{};
        float mScale = 0;
        bool mVisible = false;
        bool mActor = false;

        ~Entry()
        {
            if (mFilter)
                mNode->removeCullCallback(mFilter);
        }
    };

    WorldScene::WorldScene(InteriorPresenter& presenter, osg::Camera& camera, Resource::ResourceSystem& resources)
        : mPresenter(presenter)
        , mCamera(camera)
        , mResources(resources)
    {
    }

    WorldScene::~WorldScene() = default;

    void WorldScene::addCell(const MWWorld::CellStore* cell)
    {
        if (!cell->isExterior() && cell->getCell()->isQuasiExterior())
            return;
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
        if (!ptr.getCell()->isExterior() && ptr.getCell()->getCell()->isQuasiExterior())
            return;
        auto entry = std::make_unique<Entry>();
        entry->mCell = ptr.getCell();
        entry->mNode = ptr.getRefData().getBaseNode();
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
            entry->mModel = VFS::Path::Normalized(path.substr(7));
            entry->mFilter = new AuxiliaryViews(mCamera);
            entry->mNode->addCullCallback(entry->mFilter);
        }
        else if (animated)
            entry->mActor = true;
        else
            return;
        mEntries.emplace(ptr.mRef, std::move(entry));
        mDirty = true;
    }

    void WorldScene::insertActor(const MWWorld::Ptr& ptr)
    {
        if (!ptr.getCell()->isExterior() && ptr.getCell()->getCell()->isQuasiExterior())
            return;
        auto entry = std::make_unique<Entry>();
        entry->mCell = ptr.getCell();
        entry->mNode = ptr.getRefData().getBaseNode();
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
        if (entry.mapped()->mFilter)
            entry.mapped()->mFilter->mConverted = false;
        mEntries.insert(std::move(entry));
        mDirty = true;
    }

    bool WorldScene::update(const Render::CameraView& view, const Render::Perspective& projection,
        const Render::Color& ambient, const Render::Color& sun, const osg::Vec4f& direction, const Render::Color& fog,
        float fogStart, float fogEnd, osg::Texture* depth, osg::Group* player, const ExteriorFrame& exterior)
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
                if (entry->mActor)
                    continue;
                if (entry->mLight)
                    room.mLights.push_back({ entry->mId, {}, *entry->mLight });
                else
                    cell.mPlacements.push_back({ entry->mId, entry->mModel, {}, 1.f });
            }
            const std::string& pattern = Settings::shaders().mNormalMapPattern;
            if (!outside)
                mLayer.reset();
            if (outside || !cell.mPlacements.empty())
            {
                try
                {
                    const auto suffix
                        = Settings::shaders().mAutoUseObjectNormalMaps ? std::string_view(pattern) : std::string_view{};
                    if (mLayer)
                        mLayer->updateGrid(mResources, cell, room, suffix);
                    else
                        mLayer = mPresenter.prepareInterior(mResources, cell, room, suffix);
                }
                catch (const std::exception& error)
                {
                    mLayer.reset();
                    Log(Debug::Warning) << "Keeping original scene for " << cell.mCellName << ": " << error.what();
                }
            }
            for (const auto& [key, entry] : mEntries)
                if (entry->mFilter)
                    entry->mFilter->mConverted
                        = mLayer && mCells.contains(entry->mCell) && mLayer->hasModel(entry->mId);
            if (mLayer)
                mPresenter.showInterior(mLayer);
        }
        if (!mLayer)
            return false;
        std::vector<osg::Group*> actors;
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
            if (entry->mLight || (entry->mFilter && !entry->mFilter->mConverted))
                actors.push_back(entry->mNode);
            const auto& node = *entry->mNode;
            const auto& p = node.getPosition();
            const auto& q = node.getAttitude();
            const Physics::Transform pose{ { p.x(), p.y(), p.z() },
                { static_cast<float>(q.x()), static_cast<float>(q.y()), static_cast<float>(q.z()),
                    static_cast<float>(q.w()) } };
            const float scale = node.getScale().x();
            const bool enabled = (node.getNodeMask() & mCamera.getCullMask()) != 0;
            if (rebuild || entry->mPose != pose || entry->mScale != scale || entry->mVisible != enabled)
            {
                entry->mPose = pose;
                entry->mScale = scale;
                entry->mVisible = enabled;
                mLayer->update(entry->mId, enabled, pose, scale);
            }
        }
        mLayer->setActors(mCamera, actors);
        static const bool forceBackground = std::getenv("NUMIDIUM_VSG_LEGACY_LAYER") != nullptr;
        const bool legacy = forceBackground || exterior.mRequiresBackground
            || (outside
                && (!exterior.mTerrain || !exterior.mClouds || exterior.mCloudMap.empty() || exterior.mUnderwater));
        mLayer->setLegacyLayer(legacy, legacy ? depth : nullptr);
        if (outside && exterior.mTerrain)
            mLayer->setExterior(mCamera, exterior, room);
        mLayer->setCamera(view, projection);
        return outside && exterior.mTerrain;
    }
}
