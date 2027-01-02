#include "actorbounds.hpp"
#include <components/luav2/sessionrules.hpp>
#include <components/misc/vector.hpp>

#include "cellindex.hpp"
#include "worldcontent.hpp"

#include <components/debug/debuglog.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/nif/extra.hpp>
#include <components/resource/collisionshapemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>

namespace EsmLoader
{
    namespace
    {
        // Cache dimensions only. The full mesh is free to leave the resource cache.
        struct ActorModels
        {
            const VFS::Manager& mVfs;
            std::map<VFS::Path::Normalized, Misc::Vec3f> mExtents;

            Misc::Vec3f skeletonBounds(std::string_view model)
            {
                const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
                auto [it, inserted] = mExtents.try_emplace(path);
                if (!inserted || !mVfs.exists(path))
                    return it->second;
                try
                {
                    ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
                    Resource::NifFileManager files(&mVfs, &encoder.getStatelessEncoder());
                    const auto file = files.get(path);
                    for (const auto& record : file->mRecords)
                        if (const auto* box = dynamic_cast<const Nif::BSBound*>(record.get()))
                        {
                            it->second = box->mExtents;
                            break;
                        }
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Cannot read skeleton bounds from " << path.value() << ": " << error.what();
                }
                return it->second;
            }

            Misc::Vec3f read(std::string_view model, bool fallback = true)
            {
                const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
                auto [it, inserted] = mExtents.try_emplace(path);
                if (!inserted || !mVfs.exists(path))
                    return it->second;

                try
                {
                    ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
                    Resource::NifFileManager files(&mVfs, &encoder.getStatelessEncoder());
                    Resource::CollisionShapeManager shapes(&mVfs, files, 0);
                    if (const auto shape = shapes.getShape(path))
                    {
                        auto& half = it->second;
                        half = shape->mCollisionBox.mExtents;
                        if (fallback && half.length2() == 0 && shape->hasCollision())
                        {
                            const auto extent = Physics::Scene::localBounds(shape).mHalfExtents;
                            half.set(extent.mX, extent.mY, extent.mZ);
                        }
                    }
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Cannot read collision bounds from " << path.value() << ": " << error.what();
                }
                return it->second;
            }
        };

        float scaleOf(const auto& fields)
        {
            if (const auto it = fields.find("Scale"); it != fields.end())
                if (const auto* scale = std::get_if<double>(&it->second))
                    return static_cast<float>(*scale);
            return 1.f;
        }
    }

    void loadActorBounds(WorldContent& content, const VFS::Manager& vfs)
    {
        ActorModels models{ vfs, {} };
        content.mCollisionHalfExtents = [boxes = ActorModels{ vfs, {} }](std::string_view path) mutable {
            const auto half = boxes.read(path, false);
            return Physics::Point{ half.x(), half.y(), half.z() };
        };
        if (LuaV2::sessionRules(content.mRecords))
        {
            content.mLoadRagdoll = [&vfs, cache = std::map<VFS::Path::Normalized,
                std::shared_ptr<const Resource::CollisionShape>>{}](std::string_view model) mutable {
                const auto path = Misc::ResourceHelpers::correctMeshPath(VFS::Path::Normalized(model));
                auto [it, inserted] = cache.try_emplace(path);
                if (inserted && vfs.exists(path))
                {
                    try
                    {
                        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
                        Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
                        Resource::CollisionShapeManager shapes(&vfs, files, 0);
                        it->second = shapes.getShape(path);
                    }
                    catch (const std::exception& error)
                    {
                        Log(Debug::Warning) << "Cannot read ragdoll " << path.value() << ": " << error.what();
                    }
                }
                return it->second;
            };
            content.mActorBounds = [models = std::move(models)](
                                       const LuaV2::ObjectState& actor, const LuaV2::RecordCatalog* records) mutable {
                if (actor.mKind != LuaV2::Kind::Creature || !records || !actor.mRecord.starts_with("record:"))
                    return actor.mBounds;
                const auto* record = records->find(std::string_view(actor.mRecord).substr(7), "CREA");
                if (!record || record->mModel.empty())
                    return actor.mBounds;
                float scale = scaleOf(actor.mAttributes);
                if (const auto it = record->mFields.find("BaseScale"); it != record->mFields.end())
                    if (const auto* base = std::get_if<double>(&it->second))
                        scale *= static_cast<float>(*base);
                const auto half = models.skeletonBounds(record->mModel) * scale;
                // The forward extent can include a tail. Both movement and interaction
                // must fit the upright cylinder defined by the width and height.
                const float radius = std::min(half.x(), half.z());
                if (radius > 0 && radius <= 256 && half.y() > 0 && half.y() <= 512 && half.z() <= 512)
                    return Physics::ActorBounds{ radius, 2 * half.z(), std::min(radius, half.y()) };
                return actor.mBounds;
            };
            return;
        }
        const auto humanoid = models.read("base_anim.nif");
        const auto beast = models.read("base_animkna.nif");
        if (humanoid.z() > 0)
            content.mEnvironment["HumanoidHeight"] = 2.0 * humanoid.z();
        if (beast.z() > 0)
            content.mEnvironment["BeastHeight"] = 2.0 * beast.z();

        content.mActorBounds = [models = std::move(models), humanoid, beast, index = content.mIndex](
                                   const LuaV2::ObjectState& actor, const LuaV2::RecordCatalog* records) mutable {
            auto half = humanoid;
            float scale = scaleOf(actor.mAttributes);
            if (actor.mKind == LuaV2::Kind::Creature)
            {
                if (!actor.mModel.empty())
                    half = models.read(actor.mModel);
                if (records && actor.mRecord.starts_with("record:"))
                    if (const auto* record = records->find(std::string_view(actor.mRecord).substr(7), "Creatures"))
                        scale *= scaleOf(record->mFields);
            }
            else if (index)
            {
                std::string_view race = actor.mMorrowind ? std::string_view(actor.mMorrowind->mRace) : std::string_view{};
                if (const auto it = actor.mAttributes.find("Race"); it != actor.mAttributes.end())
                    if (const auto* value = std::get_if<std::string>(&it->second))
                        race = *value;
                if (!race.empty() && index->mBeastRaces.contains(ESM::RefId::stringRefId(race)))
                    half = beast;
            }
            half *= scale;
            const float radius = std::max(half.x(), half.y());
            if (radius > 0 && radius <= 256 && half.y() > 0 && half.z() > 0 && half.z() <= 512)
                return Physics::ActorBounds{ radius, 2 * half.z(), std::min(radius, half.y()) };
            return actor.mBounds;
        };
    }
}
