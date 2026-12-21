#include "interiorcollision.hpp"
#include "interiordoor.hpp"

#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/collisionshapemanager.hpp>
#include <components/nif/collisionloader.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>
#include <components/debug/debuglog.hpp>

#include <components/esm3/loadland.hpp>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>

namespace EsmLoader
{
    namespace
    {
        Physics::Body terrain(const InteriorCell& cell)
        {
            constexpr int side = ESM::Land::LAND_SIZE;
            constexpr float step = ESM::Land::REAL_SIZE / (side - 1);
            auto shape = std::make_shared<Resource::CollisionShape>();
            const auto& heights = cell.mLand->mHeights;
            shape->mRoot = Resource::Heightfield{ side, side, step, { std::begin(heights), std::end(heights) }, true };
            const auto x = static_cast<float>(std::get<double>(cell.mEnvironment.at("GridX")));
            const auto y = static_cast<float>(std::get<double>(cell.mEnvironment.at("GridY")));
            return { 0, shape, { { x * ESM::Land::REAL_SIZE, y * ESM::Land::REAL_SIZE, 0 } }, 1,
                Physics::Layer::Terrain };
        }

        Physics::Transform pose(const ESM::Position& position)
        {
            // Match MWWorld::Scene. Compose rotations in OSG order.
            const auto rotation = Misc::Convert::makeOsgQuat(position);
            return { { position.pos[0], position.pos[1], position.pos[2] },
                { static_cast<float>(rotation.x()), static_cast<float>(rotation.y()), static_cast<float>(rotation.z()),
                    static_cast<float>(rotation.w()) } };
        }
    }

    Physics::InteractionMeshLoader cacheInteractionMeshes(Physics::InteractionMeshLoader load)
    {
        using Mesh = std::weak_ptr<const Resource::CollisionShape>;
        struct Cache
        {
            std::mutex mMutex;
            // Only live placements retain geometry. An empty optional caches a missing mesh.
            std::map<VFS::Path::Normalized, std::optional<Mesh>> mMeshes;
            unsigned mLoadsSinceCleanup = 0;
        };

        return [cache = std::make_shared<Cache>(), load = std::move(load)](const Resource::CollisionShape& body) {
            // Terrain and procedural bodies have no file to refine.
            if (body.mFileName.empty())
                return std::shared_ptr<const Resource::CollisionShape>{};

            std::lock_guard lock(cache->mMutex);
            auto& meshes = cache->mMeshes;
            if (const auto it = meshes.find(body.mFileName); it != meshes.end())
            {
                if (!it->second)
                    return std::shared_ptr<const Resource::CollisionShape>{};
                if (auto mesh = it->second->lock())
                    return mesh;
            }

            // Reclaim stale keys and old misses in batches, off the cell unload path.
            if (++cache->mLoadsSinceCleanup == 64)
            {
                std::erase_if(meshes, [](const auto& entry) { return !entry.second || entry.second->expired(); });
                cache->mLoadsSinceCleanup = 0;
            }
            auto mesh = load(body);
            meshes[body.mFileName] = mesh ? std::optional<Mesh>(mesh) : std::nullopt;
            return mesh;
        };
    }

    std::shared_ptr<const Resource::CollisionShape> loadInteractionMesh(
        const Resource::CollisionShape& body, const VFS::Manager& vfs)
    {
        if (!body.mFileName.value().ends_with(".nif"))
            return {};
        try
        {
            ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
            Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
            Nif::CollisionLoader loader;
            return loader.loadInteractionMesh(*files.get(body.mFileName));
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Cannot read interaction mesh " << body.mFileName.value() << ": " << error.what();
            return {};
        }
    }

    Physics::Point itemBase(std::string_view model, const VFS::Manager& vfs)
    {
        const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
        if (!path.value().ends_with(".nif"))
            return {};
        try
        {
            ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
            Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
            Nif::CollisionLoader loader;
            if (const auto mesh = loader.loadVisualMesh(*files.get(path)))
            {
                const auto bounds = Physics::Scene::localBounds(mesh);
                return { bounds.mCenter.mX, bounds.mCenter.mY, bounds.mMin.mZ };
            }
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Cannot read item bounds " << path.value() << ": " << error.what();
        }
        return {};
    }

    void loadActorHeights(InteriorCell& cell, const VFS::Manager& vfs)
    {
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
        Resource::CollisionShapeManager shapes(&vfs, files, 0);
        // Replicate the authored vertical extent independently of the movement cylinder.
        // All NPCs share these two skeletons, with race and reference scaling applied later.
        const auto readHeight = [&](const char* name, const char* key) {
            const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(name));
            if (!vfs.exists(path))
                return;
            if (const auto shape = shapes.getShape(path))
            {
                const float height = 2 * shape->mCollisionBox.mExtents.z();
                if (height > 0 && height <= 1024)
                    cell.mEnvironment[key] = double(height);
            }
        };
        readHeight("base_anim.nif", "HumanoidHeight");
        readHeight("base_animkna.nif", "BeastHeight");
    }

    void loadCollision(InteriorCell& cell, const VFS::Manager& vfs)
    {
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
        Resource::CollisionShapeManager shapes(&vfs, files, 0);
        for (const auto& actor : cell.mActorModels)
        {
            const auto path = Misc::ResourceHelpers::correctMeshPath(actor.mModel);
            if (!path.value().ends_with(".nif") || !vfs.exists(path))
                continue;
            try
            {
                const auto shape = shapes.getShape(path);
                if (!shape)
                    continue;
                auto half = shape->mCollisionBox.mExtents;
                if (half.length2() == 0 && shape->hasCollision())
                {
                    const auto extent = Physics::Scene::localBounds(shape).mHalfExtents;
                    half = osg::Vec3f(extent.mX, extent.mY, extent.mZ);
                }
                const float radius = std::max(half.x(), half.y()) * actor.mScale;
                const float height = 2 * half.z() * actor.mScale;
                if (radius > 0 && radius <= 256 && height >= 2 * radius && height <= 1024)
                    cell.mActorShapes[actor.mId] = { .mRadius = radius, .mHeight = height };
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Cannot read actor bounds from " << path.value() << ": " << error.what();
            }
        }
        Physics::Geometry geometry;
        cell.mOpenDoors.clear();
        if (cell.mLand)
            geometry.push_back(terrain(cell));
        for (const auto& ref : cell.mPlacements)
        {
            const auto path = Misc::ResourceHelpers::correctMeshPath(ref.mModel);
            if (!path.value().ends_with(".nif"))
                throw std::runtime_error("Unsupported collision model: " + std::string(path.value()));
            auto shape = shapes.getShape(path);
            if (!shape || !shape->hasCollision()
                || shape->mVisualCollisionType != Resource::VisualCollisionType::None)
                continue;

            const auto layer = cell.mDoors.contains(ref.mId) ? Physics::Layer::Door : Physics::Layer::World;
            geometry.push_back({ ref.mId, std::move(shape), pose(ref.mPosition), ref.mScale, layer });
            if (cell.mDoors.contains(ref.mId) && !cell.mDoors.at(ref.mId).mAttributes.contains("Teleport"))
            {
                auto open = ref.mPosition;
                open.rot[2] += std::numbers::pi_v<float> / 2;
                cell.mOpenDoors.emplace(ref.mId, pose(open));
            }
        }
        cell.mGeometry = std::move(geometry);
    }
}
