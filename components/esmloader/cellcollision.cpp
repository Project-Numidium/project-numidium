#include "cellcollision.hpp"
#include "worldcontent.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/nif/collisionloader.hpp>
#include <components/nif/node.hpp>
#include <components/nif/havokcollision.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/animation.hpp>
#include <components/resource/collisionshapemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/manager.hpp>

#include <components/esm3/loadland.hpp>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>

namespace EsmLoader
{
    namespace
    {
        Physics::Transform pose(const ESM::Position& position)
        {
            const auto rotation = Misc::Convert::placementRotation(position.rot);
            return { { position.pos[0], position.pos[1], position.pos[2] },
                { static_cast<float>(rotation.x), static_cast<float>(rotation.y), static_cast<float>(rotation.z),
                    static_cast<float>(rotation.w) } };
        }

        // Bake only the rigid channels. Jolt and the renderer consume the same model-space
        // delta, including the pivot inherited from any non-animated parent nodes.
        Physics::PartTrack makeTrack(const Nif::NIFFile& file, const Placement& ref,
            const Resource::CollisionShape* shape, std::string_view sequenceName, float seconds)
        {
            float start = 0;
            std::map<std::string, const Nif::NiKeyframeData*> channels;
            for (const auto& record : file.mRecords)
            {
                const auto* sequence = dynamic_cast<const Nif::NiControllerSequence*>(record.get());
                if (!sequence || sequence->mName != sequenceName)
                    continue;
                start = sequence->mStartTime;
                for (const auto& block : sequence->mControlledBlocks)
                {
                    if (block.mInterpolator.empty())
                        continue;
                    const auto* channel
                        = dynamic_cast<const Nif::NiTransformInterpolator*>(block.mInterpolator.getPtr());
                    if (!channel || channel->mData.empty())
                        continue;
                    auto name = block.mNodeName;
                    if (!block.mStringPalette.empty())
                    {
                        const auto& names = block.mStringPalette->mPalette;
                        const auto offset = block.mNodeNameOffset;
                        if (offset >= names.size())
                            continue;
                        name = names.substr(offset, names.find('\0', offset) - offset);
                    }
                    channels[name] = channel->mData.getPtr();
                }
            }

            std::vector<std::uint32_t> nodes;
            if (shape && !shape->mParts.empty())
            {
                for (const auto& part : shape->mParts)
                    nodes.push_back(part.mNode);
            }
            else
            {
                // A visual-only placement has no Jolt assembly to supply the node IDs.
                for (const auto& record : file.mRecords)
                    if (const auto* node = dynamic_cast<const Nif::NiAVObject*>(record.get());
                        node && channels.contains(node->mName))
                        nodes.push_back(node->mRecordIndex);
            }
            if (nodes.empty())
                return {};
            const auto transform = pose(ref.mPosition);
            const auto& [x, y, z] = transform.mPosition;
            const auto& q = transform.mRotation;
            auto placement = glm::mat4_cast(glm::quat(q[3], q[0], q[1], q[2]));
            placement[3] = { x, y, z, 1.f };
            const auto count = static_cast<unsigned>(std::ceil(seconds * 60));
            using Frame = std::vector<Physics::RigidState>;
            auto frames = std::make_shared<std::vector<Frame>>(count + 1);
            for (const auto index : nodes)
            {
                const auto& node = dynamic_cast<const Nif::NiAVObject&>(*file.mRecords.at(index));
                const auto channel = channels.find(node.mName);
                if (channel == channels.end())
                    throw std::runtime_error("Missing " + std::string(sequenceName) + " channel for " + node.mName);
                const Nif::TransformTrack controller(*channel->second);
                glm::mat4 ancestors(1.f);
                std::size_t depth = 0;
                for (auto* current = &node; !current->mParents.empty();)
                {
                    if (++depth > file.mRecords.size())
                        throw std::runtime_error("Cyclic kinematic node hierarchy");
                    current = current->mParents.front();
                    ancestors = current->mTransform.matrix() * ancestors;
                }
                const auto rest = node.mTransform.matrix();
                const auto inverse = glm::inverse(ancestors * rest);
                for (unsigned i = 0; i <= count; ++i)
                {
                    const auto sample = controller.sample(start + seconds * i / count);
                    auto local = rest;
                    if (sample.mRotation)
                    {
                        local = glm::mat4_cast(glm::quat(glm::normalize(*sample.mRotation)));
                        local[3] = rest[3];
                    }
                    if (sample.mTranslation)
                        local[3] = glm::vec4(*sample.mTranslation, 1.f);
                    auto delta = ancestors * local * inverse;
                    delta[3] = glm::vec4(glm::vec3(delta[3]) * ref.mScale, 1.f);
                    const auto world = placement * delta;
                    const auto p = world[3];
                    const auto r = glm::quat_cast(world);
                    (*frames)[i].push_back({ index,
                        { { float(p.x), float(p.y), float(p.z) },
                            { float(r.x), float(r.y), float(r.z), float(r.w) } } });
                }
            }
            return [frames, count](float progress) {
                const float sample = std::clamp(progress, 0.f, 1.f) * count;
                const auto index = static_cast<unsigned>(sample);
                auto poses = frames->at(index);
                if (index < count)
                    for (std::size_t i = 0; i < poses.size(); ++i)
                        poses[i].mPose
                            = Physics::interpolate(poses[i].mPose, (*frames)[index + 1][i].mPose, sample - index);
                return poses;
            };
        }

        void collectSequences(const Nif::NIFFile& file, PlacementSequences& clips)
        {
            for (const auto& record : file.mRecords)
            {
                const auto* sequence = dynamic_cast<const Nif::NiControllerSequence*>(record.get());
                if (!sequence || sequence->mName.empty())
                    continue;
                const float duration = sequence->mStopTime - sequence->mStartTime;
                if (!(duration > 0 && duration <= 60))
                    continue;
                auto& clip = clips[sequence->mName];
                clip.mSeconds = duration;
                if (!sequence->mTextKeys.empty())
                {
                    SceneUtil::TextKeyMap keys;
                    if (const auto* events = dynamic_cast<const Nif::NiTextKeyExtraData*>(sequence->mTextKeys.getPtr()))
                        Nif::extractTextKeys(events, keys);
                    for (const auto& [time, text] : keys)
                        clip.mEvents.emplace(time - sequence->mStartTime, text);
                }
            }
        }

        // A door can have a dedicated return clip. Both clips use the same normalized
        // openness, so reversal, snapshots and collision probes share one clock.
        bool bindSequence(const PlacementSequences& clips, Physics::Body& body, LuaV2::Mechanism& rule)
        {
            const auto forward = clips.find(rule.mSequence);
            if (forward == clips.end() || !forward->second.mTrack)
                return false;
            rule.mSeconds = forward->second.mSeconds;
            rule.mEvents = forward->second.mEvents;
            body.mTrack = forward->second.mTrack;
            if (const auto back = clips.find(rule.mReverseSequence); back != clips.end() && back->second.mTrack)
            {
                rule.mReverseSeconds = back->second.mSeconds;
                rule.mReverseEvents = back->second.mEvents;
                body.mReturnTrack = back->second.mTrack;
            }
            return true;
        }

        Physics::Body terrain(const CellContent& cell)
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

    std::optional<Physics::Scene::LocalBounds> itemBounds(std::string_view model, const VFS::Manager& vfs)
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
                return Physics::Scene::localBounds(mesh);
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Cannot read item bounds " << path.value() << ": " << error.what();
        }
        return {};
    }

    void loadCollision(CellContent& cell, const VFS::Manager& vfs)
    {
        ToUTF8::Utf8Encoder encoder(ToUTF8::WINDOWS_1252);
        Resource::NifFileManager files(&vfs, &encoder.getStatelessEncoder());
        Resource::CollisionShapeManager shapes(&vfs, files, 0);
        Physics::Geometry geometry, triggers;
        cell.mOpenDoors.clear();
        cell.mSequences.clear();
        if (cell.mLand)
            geometry.push_back(terrain(cell));
        for (const auto& ref : cell.mPlacements)
        {
            const auto path = Misc::ResourceHelpers::correctMeshPath(ref.mModel);
            if (!path.value().ends_with(".nif"))
                throw std::runtime_error("Unsupported collision model: " + std::string(path.value()));
            if (cell.mActivators.contains(ref.mId))
            {
                const auto file = files.get(path);
                auto sensor = std::make_shared<Resource::CollisionShape>();
                sensor->mFileName = path;
                for (const auto& record : file->mRecords)
                    if (const auto* node = dynamic_cast<const Nif::NiAVObject*>(record.get()))
                        Nif::appendHavokTrigger(*node, *sensor);
                if (sensor->hasCollision())
                    triggers.push_back({ ref.mId, std::move(sensor), pose(ref.mPosition), ref.mScale, Physics::Layer::Trigger });
            }
            auto shape = shapes.getShape(path);
            const bool collides = shape && shape->hasCollision()
                && shape->mVisualCollisionType == Resource::VisualCollisionType::None;
            if (cell.mActivators.contains(ref.mId) || cell.mMechanisms.contains(ref.mId))
            {
                const auto file = files.get(path);
                PlacementSequences clips;
                collectSequences(*file, clips);
                for (auto& [name, clip] : clips)
                {
                    try
                    {
                        clip.mTrack = makeTrack(*file, ref, collides ? shape.get() : nullptr, name, clip.mSeconds);
                    }
                    catch (const std::runtime_error& error)
                    {
                        Log(Debug::Verbose) << "No rigid track for " << path.value() << ": " << error.what();
                    }
                }
                if (!clips.empty())
                    cell.mSequences.emplace(ref.mId, std::move(clips));
            }
            if (!collides)
            {
                cell.mMechanisms.erase(ref.mId);
                continue;
            }

            const auto layer = cell.mDoors.contains(ref.mId) ? Physics::Layer::Door : Physics::Layer::World;
            geometry.push_back({ ref.mId, std::move(shape), pose(ref.mPosition), ref.mScale, layer, ref.mNoSettle });
            auto& body = geometry.back();
            if (body.mShape->mParts.empty())
                cell.mMechanisms.erase(ref.mId);
            if (const auto rule = cell.mMechanisms.find(ref.mId); rule != cell.mMechanisms.end())
            {
                if ((layer != Physics::Layer::Door || !cell.mDoors.at(ref.mId).mAttributes.contains("Teleport"))
                    && cell.mSequences.contains(ref.mId)
                    && bindSequence(cell.mSequences.at(ref.mId), body, rule->second))
                    continue;
                cell.mMechanisms.erase(rule);
            }
            if (!cell.mActivators.contains(ref.mId))
                cell.mSequences.erase(ref.mId);
            if (body.mShape->mParts.empty() && cell.mActivators.contains(ref.mId))
                continue;
            // Split an animated assembly into independent Jolt bodies even
            // when the asset has no conventional open/close sequence.
            if (const auto it = cell.mSequences.find(ref.mId); it != cell.mSequences.end())
                for (const auto& [name, clip] : it->second)
                    if (clip.mTrack)
                    {
                        body.mTrack = clip.mTrack;
                        break;
                    }
            if (cell.mDoors.contains(ref.mId) && !cell.mDoors.at(ref.mId).mAttributes.contains("Teleport"))
            {
                auto open = ref.mPosition;
                open.rot[2] += std::numbers::pi_v<float> / 2;
                cell.mOpenDoors.emplace(ref.mId, pose(open));
            }
        }
        cell.mTriggers = triggers.empty() ? nullptr : std::make_shared<Physics::Scene>(triggers);
        cell.mGeometry = std::move(geometry);
    }
}
