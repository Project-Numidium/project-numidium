#include "interioractors.hpp"

#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/egm.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <cstring>
#include <map>
#include <set>

namespace MWRender
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Path = VFS::Path::Normalized;
        using Outfit = std::vector<Render::Attachment>;

        struct Part
        {
            std::shared_ptr<const Render::Mesh> mMesh;
            Render::Surface mSurface;
            glm::mat4 mBind{ 1.f };
        };

        struct Instance
        {
            size_t mNode;
            size_t mSocket = Render::NoParent;
            glm::mat4 mOffset{ 1.f };
            std::vector<size_t> mJoints;
        };

        template <class T, size_t N>
        void copy(std::vector<T>& out, Render::FloatStream<N> stream)
        {
            static_assert(sizeof(T) == N * sizeof(float));
            out.resize(stream.size());
            if (!out.empty())
                std::memcpy(out.data(), stream.mBytes.data(), out.size() * sizeof(T));
        }

        Render::TexturePtr texture(
            Resource::ResourceSystem& resources, const Render::TextureView& view, std::string_view suffix = {})
        {
            if (const auto* path = std::get_if<std::string_view>(&view.mSource); path && !path->empty())
            {
                const auto& vfs = *resources.getVFS();
                auto fixed = Misc::ResourceHelpers::correctTexturePath(Path(*path), vfs);
                if (!suffix.empty())
                {
                    std::string name(fixed.value());
                    const auto dot = name.rfind('.');
                    if (dot == std::string::npos)
                        return {};
                    name.insert(dot, suffix);
                    fixed = Path(name);
                    if (!vfs.exists(fixed))
                        return {};
                }
                return resources.getImageManager()->getImage(fixed);
            }
            if (const auto* pixels = std::get_if<Render::ImageView>(&view.mSource); pixels && suffix.empty())
                return Render::embeddedTexture(*pixels);
            return {};
        }

        void material(Render::Surface& surface, const Nif::NiAVObject& object, Resource::ResourceSystem& resources)
        {
            for (const auto& prop : object.mProperties)
            {
                if (prop.empty())
                    continue;
                if (auto* value = dynamic_cast<const Nif::NiMaterialProperty*>(prop.getPtr()))
                {
                    const auto data = Nif::describeMaterial(*value);
                    auto& colors = *surface.mColors;
                    colors.mDiffuse = glm::make_vec4(data.mDiffuse.data());
                    colors.mAmbient = glm::make_vec4(data.mAmbient.data());
                    colors.mEmission = glm::make_vec4(data.mEmissive.data());
                    colors.mEmission.w = data.mEmissiveMultiplier;
                    colors.mSpecular = glm::make_vec4(data.mSpecular.data());
                    colors.mSpecular.w = data.mShininess;
                }
                if (auto* value = dynamic_cast<const Nif::NiVertexColorProperty*>(prop.getPtr()))
                    surface.mColors->mVertexMode = static_cast<unsigned>(value->mVertexMode);
                if (auto* alpha = dynamic_cast<const Nif::NiAlphaProperty*>(prop.getPtr()))
                {
                    surface.mBlend = alpha->useAlphaBlending();
                    surface.mAdditive = static_cast<unsigned>(alpha->destinationBlendMode()) == 0;
                    surface.mTest = alpha->useAlphaTesting() ? static_cast<unsigned>(alpha->alphaTestMode()) : 0;
                    surface.mCutoff = alpha->mThreshold / 255.f;
                }
                using Textures = Nif::NiTexturingProperty;
                if (auto* maps = dynamic_cast<const Textures*>(prop.getPtr()))
                {
                    if (auto base = Nif::describeTexture(*maps, Textures::BaseTexture))
                    {
                        surface.mBase = texture(resources, *base);
                        if (Settings::shaders().mAutoUseObjectNormalMaps)
                            surface.mNormal = texture(resources, *base, Settings::shaders().mNormalMapPattern.get());
                    }
                    if (auto glow = Nif::describeTexture(*maps, Textures::GlowTexture))
                        surface.mGlow = texture(resources, *glow);
                }
            }
        }

        std::vector<Part> loadParts(Resource::ResourceSystem& resources, const Path& path)
        {
            const auto file = resources.getNifFileManager()->get(path);
            const auto hierarchy = Nif::describeHierarchy(*file);
            std::vector<Part> result;
            const auto object = [&](const Render::SceneNode* node) -> const Nif::NiAVObject& {
                return static_cast<const Nif::NiAVObject&>(*file->mRecords[node->mId - 1]);
            };
            hierarchy.traverse([&](size_t, Render::ScenePath nodes, const glm::dmat4& world) {
                const auto* geometry = dynamic_cast<const Nif::NiGeometry*>(&object(nodes.back()));
                if (!geometry)
                    return;
                const auto view = Nif::describeMesh(*geometry);
                const auto triangles = Render::triangleIndices(view);
                if (triangles.empty())
                    return;
                auto mesh = std::make_shared<Render::Mesh>();
                copy(mesh->mPositions, view.mPositions);
                copy(mesh->mNormals, view.mNormals);
                copy(mesh->mColors, view.mColors);
                if (!view.mTexCoords.empty())
                    copy(mesh->mUV, view.mTexCoords.front());
                mesh->mIndices.assign(triangles.begin(), triangles.end());
                auto& part = result.emplace_back();
                part.mBind = glm::mat4(world);
                part.mSurface.mColors.emplace().mVertexMode
                    = static_cast<unsigned>(Nif::NiVertexColorProperty::VertexMode::VertMode_SrcAmbDif);
                for (const auto* node : nodes)
                    material(part.mSurface, object(node), resources);
                if (!geometry->mSkin.empty())
                {
                    const auto& instance = geometry->mSkin.get();
                    mesh->mSkin = Nif::describeSkin(instance, mesh->mPositions.size());
                    // Remove the skin's private rig transform before applying the shared character palette.
                    glm::mat4 root(1.f);
                    for (const auto* node : nodes)
                    {
                        if (node == nodes.back())
                            break;
                        root *= object(node).mTransform.matrix();
                        if (!instance.mRoot.empty() && &object(node) == instance.mRoot.getPtr())
                            break;
                    }
                    part.mBind = part.mBind * mesh->mSkin->mTransform * glm::inverse(root);
                }
                part.mMesh = std::move(mesh);
            });
            return result;
        }

        std::vector<float> weights(const LuaV2::RecordDefinition& record, std::string_view field)
        {
            std::vector<float> result;
            if (auto it = record.mArrays.find(field); it != record.mArrays.end())
                for (const auto& value : it->second)
                    if (const auto* weight = std::get_if<double>(&value))
                        result.push_back(static_cast<float>(*weight));
            return result;
        }

        Path asset(std::string_view path)
        {
            return Misc::ResourceHelpers::correctMeshPath(Path(path));
        }

        std::string field(lua_State* lua, const char* key)
        {
            lua_rawgetfield(lua, -1, key);
            const std::string value(checkString(lua, -1));
            lua_pop(lua, 1);
            return value;
        }

        std::vector<Path> parts(lua_State* lua, const char* name)
        {
            std::vector<Path> result;
            lua_rawgetfield(lua, -1, name);
            const int count = lua_objlen(lua, -1);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, -1, i);
                result.push_back(asset(checkString(lua, -1)));
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
            return result;
        }

        struct Actor
        {
            size_t mRoot = Render::NoParent;
            glm::dvec3 mFeet{};
            std::vector<glm::mat4> mLocal, mWorld;
            std::vector<Instance> mParts;
            float mTime = 0;
            float mWalking = 0;
        };
    }

    struct InteriorActors::Impl
    {
        Resource::ResourceSystem& mResources;
        Render::Hierarchy& mParent;
        std::uint64_t mNextId = 1;
        std::vector<size_t> mFree;
        std::map<std::string, size_t, std::less<>> mBones;
        std::map<Path, std::vector<Part>> mTemplates;
        std::map<Path, Path> mMorphs;
        std::vector<Render::Joint> mJoints;
        Nif::ActorClip mIdle;
        Nif::ActorClip mWalk;
        std::map<std::string, Outfit> mOutfits;
        std::map<std::string, Actor> mActors;

        Impl(Resource::ResourceSystem& resources, Render::Hierarchy& parent)
            : mResources(resources)
            , mParent(parent)
        {
        }

        Outfit describe(lua_State* lua, const std::string& head) const
        {
            Outfit result;
            for (const auto& model : parts(lua, "Body"))
                result.push_back({ std::string(model.value()), {}, glm::mat4(1.f) });
            const auto faces = parts(lua, "Head");
            if (faces.empty())
                return result;
            glm::mat4 offset(1.f);
            // Rigid attachments share the neutral face mesh's local coordinate system.
            const auto face = mResources.getNifFileManager()->get(faces.front());
            for (const auto& record : face->mRecords)
            {
                const auto* skin = dynamic_cast<const Nif::NiSkinInstance*>(record.get());
                if (!skin || skin->mData.empty())
                    continue;
                for (size_t i = 0; i < skin->mBones.size() && i < skin->mData->mBones.size(); ++i)
                    if (!skin->mBones[i].empty() && Misc::StringUtils::lowerCase(skin->mBones[i]->mName) == head)
                        offset = skin->mData->mBones[i].mTransform.matrix();
                break;
            }
            for (const auto& model : faces)
                result.push_back({ std::string(model.value()), head, offset });
            return result;
        }

        void shape(std::vector<Part>& parts, const Path& path, const LuaV2::RecordDefinition& record)
        {
            auto file = mMorphs.find(path);
            if (file == mMorphs.end() || !mResources.getVFS()->exists(file->second))
                return;
            auto symmetric = weights(record, "SymmetricShapeWeights");
            auto asymmetric = weights(record, "AsymmetricShapeWeights");
            if (symmetric.empty() && asymmetric.empty())
                return;
            try
            {
                auto input = mResources.getVFS()->get(file->second);
                std::string tri(file->second.value());
                const auto extension = tri.rfind('.');
                if (extension != std::string::npos)
                    tri.replace(extension, std::string::npos, ".tri");
                const Path topology(tri);
                auto metadata = mResources.getVFS()->exists(topology) ? mResources.getVFS()->get(topology) : nullptr;
                const auto offsets = Nif::readEgm(*input, symmetric, asymmetric);
                for (auto& part : parts)
                {
                    const auto& positions = part.mMesh->mPositions;
                    if (positions.size() != offsets.size()
                        && (!metadata || !Nif::matchesNeutralMesh(*metadata, positions, offsets.size())))
                        continue;
                    // Only the actor with this face owns the new neutral mesh.
                    auto copy = std::make_shared<Render::Mesh>(*part.mMesh);
                    Render::applyMorph(copy->mPositions, offsets, 1.f);
                    part.mMesh = std::move(copy);
                    Log(Debug::Verbose) << "Actor morph " << record.mId << " " << file->second.value() << " vertices "
                                        << offsets.size();
                    return;
                }
                Log(Debug::Warning) << "No matching mesh for " << file->second.value();
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Skipping " << file->second.value() << ": " << error.what();
            }
        }

        size_t allocate()
        {
            size_t index = mParent.mNodes.size();
            if (mFree.empty())
                mParent.mNodes.emplace_back();
            else
            {
                index = mFree.back();
                mFree.pop_back();
            }
            mParent.mNodes[index].mId = mNextId++;
            return index;
        }

        void release(size_t index)
        {
            mParent.mNodes[index] = {};
            mFree.push_back(index);
        }

        void create(Actor& actor, const Outfit& outfit, const LuaV2::RecordDefinition* record)
        {
            actor.mRoot = allocate();
            mParent.mRoots.push_back(actor.mRoot);
            actor.mWorld.resize(mJoints.size());
            for (const auto& joint : mJoints)
                actor.mLocal.push_back(joint.mBind);
            for (const auto& attachment : outfit)
            {
                Path path(attachment.mModel);
                auto it = mTemplates.find(path);
                if (it == mTemplates.end())
                    it = mTemplates.emplace(path, loadParts(mResources, path)).first;
                auto parts = it->second;
                if (record)
                    shape(parts, path, *record);
                for (auto& part : parts)
                {
                    const auto bone = mBones.find(attachment.mJoint);
                    if (!part.mMesh->mSkin && !attachment.mJoint.empty() && bone == mBones.end())
                        continue;
                    auto& link = actor.mParts.emplace_back();
                    link.mNode = allocate();
                    mParent.mNodes[actor.mRoot].mChildren.push_back({ link.mNode });
                    auto& node = mParent.mNodes[link.mNode];
                    node.mMesh = std::move(part.mMesh);
                    node.mSurface = std::make_unique<Render::Surface>(std::move(part.mSurface));
                    node.mLocal = part.mBind;
                    if (const auto& skin = node.mMesh->mSkin)
                    {
                        node.mDeformation = std::make_unique<Render::Deformation>();
                        node.mDeformation->mPose.resize(skin->mBones.size());
                        for (const auto& joint : skin->mBones)
                        {
                            const auto target = mBones.find(joint.mName);
                            link.mJoints.push_back(target == mBones.end() ? Render::NoParent : target->second);
                        }
                    }
                    else if (bone != mBones.end())
                    {
                        link.mSocket = bone->second;
                        link.mOffset = attachment.mOffset * part.mBind;
                    }
                }
            }
        }

        void pose(Actor& actor, const Nif::ActorClip& clip)
        {
            for (const auto& [name, channel] : clip.mTracks)
                if (const auto bone = mBones.find(name); bone != mBones.end())
                {
                    auto& local = actor.mLocal[bone->second];
                    local = clip.sample(channel, actor.mTime, local);
                }
            for (size_t i = 0; i < mJoints.size(); ++i)
            {
                const auto parent = mJoints[i].mParent;
                actor.mWorld[i] = parent == Render::NoParent ? actor.mLocal[i] : actor.mWorld[parent] * actor.mLocal[i];
            }
            for (const auto& part : actor.mParts)
            {
                auto& node = mParent.mNodes[part.mNode];
                if (const auto& skin = node.mMesh->mSkin)
                    skin->palette(node.mDeformation->mPose, [&](size_t i) {
                        return part.mJoints[i] == Render::NoParent ? nullptr : &actor.mWorld[part.mJoints[i]];
                    });
                else if (part.mSocket != Render::NoParent)
                    node.mLocal = actor.mWorld[part.mSocket] * part.mOffset;
            }
        }
    };

    InteriorActors::InteriorActors(
        lua_State* lua, std::string_view policy, Resource::ResourceSystem& resources, Render::Hierarchy& parent)
        : mImpl(std::make_unique<Impl>(resources, parent))
    {
        StackGuard guard(lua);
        loadText(lua, policy, "actor presentation");
        call(lua, 0, 1);
        const auto skeleton = asset(field(lua, "Skeleton"));
        lua_rawgetfield(lua, -1, "Textures");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            resources.getImageManager()->cacheFallback(Path(checkString(lua, -2)), Path(checkString(lua, -1)));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        const auto head = Misc::StringUtils::lowerCase(field(lua, "HeadBone"));
        auto& files = *resources.getNifFileManager();
        mImpl->mJoints = Nif::describeSkeleton(*files.get(skeleton));
        for (size_t i = 0; i < mImpl->mJoints.size(); ++i)
            mImpl->mBones.emplace(Misc::StringUtils::lowerCase(mImpl->mJoints[i].mName), i);
        mImpl->mIdle.load(files.get(asset(field(lua, "Idle"))));
        mImpl->mWalk.load(files.get(asset(field(lua, "Walk"))));
        lua_rawgetfield(lua, -1, "Morphs");
        if (lua_istable(lua, -1))
        {
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                mImpl->mMorphs.emplace(asset(checkString(lua, -2)), asset(checkString(lua, -1)));
                lua_pop(lua, 1);
            }
        }
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "Outfits");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            mImpl->mOutfits.emplace(checkString(lua, -2), mImpl->describe(lua, head));
            lua_pop(lua, 1);
        }
    }

    InteriorActors::~InteriorActors() = default;

    void InteriorActors::update(const LuaV2::World& replica, std::string_view cell, std::string_view local, float dt)
    {
        auto& view = *mImpl;
        std::set<std::string_view> visible;
        for (const auto& [id, node] : replica.actors())
        {
            const auto& state = node->mState;
            const auto disabled = state.mAttributes.find("Disabled");
            if (id == local || state.mParent != cell
                || (disabled != state.mAttributes.end() && disabled->second == LuaV2::Value(true)))
                continue;
            const auto ref = state.mAttributes.find("ReferenceId");
            const auto* key = ref == state.mAttributes.end() ? nullptr : std::get_if<std::string>(&ref->second);
            if (!key && state.mKind != LuaV2::Kind::Actor)
                continue;
            const auto outfit = view.mOutfits.find(key ? *key : "Player");
            if (outfit == view.mOutfits.end())
                continue;
            visible.insert(id);
            auto [it, added] = view.mActors.try_emplace(id);
            auto& actor = it->second;
            if (added)
            {
                auto record = std::string_view(state.mRecord);
                if (record.starts_with("record:"))
                    record.remove_prefix(7);
                view.create(actor, outfit->second, replica.mRecords ? replica.mRecords->find(record) : nullptr);
            }
            const auto& p = state.mPosition;
            const glm::dvec3 feet(p.mX, p.mY, p.mZ);
            const auto delta = actor.mFeet - feet;
            if (!added && glm::dot(delta, delta) > 0.01)
                actor.mWalking = 0.12f;
            else
                actor.mWalking -= dt;
            actor.mFeet = feet;
            view.mParent.mNodes[actor.mRoot].mLocal
                = glm::rotate(glm::translate(glm::dmat4(1.), feet), -double(state.mRotation.mZ), glm::dvec3(0, 0, 1));
            actor.mTime += dt;
            view.pose(actor, actor.mWalking > 0 ? view.mWalk : view.mIdle);
        }
        std::erase_if(view.mActors, [&](const auto& entry) {
            if (visible.contains(entry.first))
                return false;
            for (const auto& part : entry.second.mParts)
                view.release(part.mNode);
            std::erase(view.mParent.mRoots, entry.second.mRoot);
            view.release(entry.second.mRoot);
            return true;
        });
    }
}
