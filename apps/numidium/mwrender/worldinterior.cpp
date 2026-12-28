#include "worldinterior.hpp"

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

    struct WorldInterior::Entry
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

    WorldInterior::WorldInterior(InteriorPresenter& presenter, osg::Camera& camera, Resource::ResourceSystem& resources)
        : mPresenter(presenter)
        , mCamera(camera)
        , mResources(resources)
    {
    }

    WorldInterior::~WorldInterior() = default;

    void WorldInterior::addCell(const MWWorld::CellStore* cell)
    {
        if (cell->isExterior() || cell->getCell()->isQuasiExterior())
            return;
        mCell = cell;
        mDirty = true;
    }

    void WorldInterior::removeCell(const MWWorld::CellStore* cell)
    {
        if (cell == mCell)
        {
            mLayer.reset();
            mCell = nullptr;
        }
        std::erase_if(mEntries, [cell](const auto& pair) { return pair.second->mCell == cell; });
    }

    void WorldInterior::insert(const MWWorld::Ptr& ptr, const std::string& mesh, bool animated, bool allowLight)
    {
        if (ptr.getCell()->isExterior() || ptr.getCell()->getCell()->isQuasiExterior())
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
        else
            return;
        mEntries.emplace(ptr.mRef, std::move(entry));
        mDirty = true;
    }

    void WorldInterior::insertActor(const MWWorld::Ptr& ptr)
    {
        if (ptr.getCell()->isExterior() || ptr.getCell()->getCell()->isQuasiExterior())
            return;
        auto entry = std::make_unique<Entry>();
        entry->mCell = ptr.getCell();
        entry->mNode = ptr.getRefData().getBaseNode();
        entry->mId = ++mNextId;
        entry->mActor = true;
        mEntries.emplace(ptr.mRef, std::move(entry));
    }

    void WorldInterior::remove(const MWWorld::Ptr& ptr)
    {
        auto it = mEntries.find(ptr.mRef);
        if (it == mEntries.end())
            return;
        if (mLayer)
            mLayer->update(it->second->mId, false, it->second->mPose);
        mEntries.erase(it);
    }

    void WorldInterior::move(const MWWorld::Ptr& old, const MWWorld::Ptr& current)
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

    void WorldInterior::update(const Render::CameraView& view, const Render::Perspective& projection,
        const Render::Color& ambient, const Render::Color& sun, const osg::Vec4f& direction, const Render::Color& fog,
        float fogStart, float fogEnd, osg::Texture* depth, osg::Group* player)
    {
        const bool rebuild = std::exchange(mDirty, false);
        if (rebuild)
        {
            EsmLoader::CellContent cell;
            cell.mCellName = mCell->getCell()->getNameId();
            constexpr float degrees = 180 / std::numbers::pi_v<float>;
            EsmLoader::Interior room{ ambient, sun, fog, fogStart, fogEnd,
                std::atan2(direction.x(), direction.y()) * degrees,
                std::atan2(direction.z(), std::hypot(direction.x(), direction.y())) * degrees, {} };
            for (const auto& [key, entry] : mEntries)
            {
                if (entry->mCell != mCell)
                    continue;
                if (entry->mActor)
                    continue;
                if (entry->mLight)
                    room.mLights.push_back({ entry->mId, {}, *entry->mLight });
                else
                    cell.mPlacements.push_back({ entry->mId, entry->mModel, {}, 1.f });
            }
            const std::string& pattern = Settings::shaders().mNormalMapPattern;
            mLayer.reset();
            if (!cell.mPlacements.empty())
            {
                try
                {
                    mLayer = mPresenter.prepareInterior(mResources, cell, room,
                        Settings::shaders().mAutoUseObjectNormalMaps ? std::string_view(pattern) : std::string_view{});
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Keeping original interior for " << cell.mCellName << ": " << error.what();
                }
            }
            for (const auto& [key, entry] : mEntries)
                if (entry->mFilter)
                    entry->mFilter->mConverted = mLayer && entry->mCell == mCell && mLayer->hasModel(entry->mId);
            if (mLayer)
                mPresenter.showInterior(mLayer);
        }
        if (!mLayer)
            return;
        std::vector<osg::Group*> actors;
        if (player)
            actors.push_back(player);
        for (const auto& [key, entry] : mEntries)
        {
            if (entry->mCell != mCell)
                continue;
            if (entry->mActor)
            {
                actors.push_back(entry->mNode);
                continue;
            }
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
        mLayer->setLegacyLayer(true, depth);
        mLayer->setCamera(view, projection);
    }
}
