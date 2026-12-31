#include "actorappearance.hpp"
#include <components/debug/debuglog.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/materialrules.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/settings/values.hpp>

#include <algorithm>
#include <components/luav2/recordservice.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/vfs/manager.hpp>
#include <cstring>
#include <glm/gtc/type_ptr.hpp>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace MWRender::Replica
{
    using namespace LuaUtil::Binding;
    namespace
    {
        // This policy also runs before the world UI is bound. Expose only immutable
        // content, with the same field and row representation as RecordService.
        using Catalog = std::weak_ptr<const LuaV2::RecordCatalog>;
        int lookup(lua_State* lua)
        {
            const auto catalog = static_cast<Catalog*>(lua_touserdata(lua, lua_upvalueindex(1)))->lock();
            const auto* def = catalog ? catalog->find(checkString(lua, 1)) : nullptr;
            if (!def)
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_newtable(lua);
            pushString(lua, def->mId);
            lua_setfield(lua, -2, "RecordId");
            pushString(lua, def->mModel);
            lua_setfield(lua, -2, "Model");
            const auto fields = [&](const auto& entries) {
                for (const auto& [name, value] : entries)
                {
                    LuaV2::RecordService::pushField(lua, *def, name);
                    lua_setfield(lua, -2, name.c_str());
                }
            };
            fields(def->mFields);
            fields(def->mArrays);
            fields(def->mRows);
            lua_setreadonly(lua, -1, true);
            return 1;
        }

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
                }
                // Some NIFs refer to a placeholder and rely on the record's texture override.
                if (!vfs.exists(fixed))
                    return {};
                return resources.getImageManager()->getImage(fixed);
            }
            if (const auto* pixels = std::get_if<Render::ImageView>(&view.mSource); pixels && suffix.empty())
                return Render::embeddedTexture(*pixels);
            return {};
        }

        void material(Render::Surface& surface, const Nif::NiAVObject& object, Resource::ResourceSystem& resources,
            bool variants, bool& unlit)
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
                {
                    unlit = value->mLightingMode == Nif::NiVertexColorProperty::LightMode::LightMode_Emissive;
                    surface.mColors->mVertexMode = static_cast<unsigned>(value->mVertexMode);
                }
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
                        if (variants)
                        {
                            surface.mNormal.reset();
                            if (auto path = std::get_if<std::string_view>(&base->mSource); path && !path->empty())
                            {
                                const auto& vfs = *resources.getVFS();
                                const auto fixed = Misc::ResourceHelpers::correctTexturePath(Path(*path), vfs);
                                const auto map = Nif::variantNormal(fixed);
                                if (map != fixed && vfs.exists(map))
                                    surface.mNormal = resources.getImageManager()->getImage(map);
                            }
                        }
                        else if (Settings::shaders().mAutoUseObjectNormalMaps)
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
                for (const auto* node : nodes)
                {
                    part.mBranch.push_back(Misc::StringUtils::lowerCase(object(node).mName));
                    // Rigid NIF add-on parts declare their parent bone in Prn extra data.
                    for (const auto& extra : object(node).getExtraList())
                        if (!extra.empty() && extra->mRecordType == Nif::RC_NiStringExtraData && extra->mName == "Prn")
                            part.mParentBone = Misc::StringUtils::lowerCase(
                                static_cast<const Nif::NiStringExtraData*>(extra.getPtr())->mData);
                }
                part.mBind = glm::mat4(world);
                part.mSurface.mColors.emplace().mVertexMode
                    = static_cast<unsigned>(Nif::NiVertexColorProperty::VertexMode::VertMode_SrcAmbDif);
                const bool variants = Nif::usesVariantNormals(file->mVersion);
                bool unlit = false;
                for (const auto* node : nodes)
                    material(part.mSurface, object(node), resources, variants, unlit);
                part.mVariants = variants;
                part.mUnlit = unlit;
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
                else if (nodes.size() > 1)
                {
                    // FaceGen rigid meshes are already in the shared neutral head space.
                    // Keep child transforms, excluding the standalone NIF root orientation.
                    part.mSocketBind = glm::mat4(1.f);
                    for (size_t i = 1; i < nodes.size(); ++i)
                        part.mSocketBind *= object(nodes[i]).mTransform.matrix();
                }
                else
                    part.mSocketBind = part.mBind;
                part.mMesh = std::move(mesh);
            });
            return result;
        }
    }
    std::vector<float> weights(lua_State* lua, const char* key)
    {
        std::vector<float> result;
        lua_rawgetfield(lua, -1, key);
        if (lua_istable(lua, -1))
        {
            const int count = lua_objlen(lua, -1);
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, -1, i);
                result.push_back(static_cast<float>(luaL_checknumber(lua, -1)));
                lua_pop(lua, 1);
            }
        }
        lua_pop(lua, 1);
        return result;
    }

    namespace
    {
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
                result.push_back(meshPath(checkString(lua, -1)));
                lua_pop(lua, 1);
            }
            lua_pop(lua, 1);
            return result;
        }
    }

    ActorAppearance::ActorAppearance(lua_State* lua, Resource::ResourceSystem& resources, Render::Hierarchy& parent)
        : mResources(resources)
        , mParent(parent)
        , mFaceGen(lua, resources)
    {
        const auto skeleton = meshPath(field(lua, "Skeleton"));
        lua_rawgetfield(lua, -1, "Textures");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            resources.getImageManager()->cacheFallback(Path(checkString(lua, -2)), Path(checkString(lua, -1)));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        const auto head = Misc::StringUtils::lowerCase(field(lua, "HeadBone"));
        mDefaultSkeleton = skeleton;
        mBodyRig.load(lua, resources, skeleton, "Poses", Misc::StringUtils::lowerCase(field(lua, "UpperBody")));
        mViewRig.load(lua, resources, meshPath(field(lua, "ViewSkeleton")), "ViewPoses", {});
        const auto root = Misc::StringUtils::lowerCase(field(lua, "MotionRoot"));
        lua_rawgetfield(lua, -1, "ViewBones");
        for (int i = 1; i <= lua_objlen(lua, -1); ++i)
        {
            lua_rawgeti(lua, -1, i);
            mViewBones.insert(Misc::StringUtils::lowerCase(std::string(checkString(lua, -1))));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        for (const auto& joint : mViewRig.mJoints)
            if (joint.mParent != Render::NoParent
                && mViewBones.contains(Misc::StringUtils::lowerCase(mViewRig.mJoints[joint.mParent].mName)))
                mViewBones.insert(Misc::StringUtils::lowerCase(joint.mName));
        mBodyRig.loadMotions(lua, resources, root);
        mViewRig.loadMotions(lua, resources, root, "ViewMotions");
        mHead = head;
        lua_rawgetfield(lua, -1, "Resolve");
        if (!lua_isfunction(lua, -1))
            throw std::invalid_argument("Expected an actor presentation resolver");
        mResolve = RegistryRef(lua, -1);

        lua_pop(lua, 1);
    }
    void ActorAppearance::build(lua_State* lua, Actor& actor, const LuaV2::World& world, std::string_view id,
        std::string_view record, std::string_view ref, const LuaV2::Attributes& attributes)
    {
        const auto outfit = describe(lua, world, record, ref, attributes, actor.mFirstPerson, actor.mSlots);
        create(actor, outfit, record);
        Log(Debug::Verbose) << "Actor outfit " << id << " record=" << record << " parts=" << outfit.mParts.size()
                            << " scale=" << actor.mScale.x << "," << actor.mScale.z;
    }

    Outfit ActorAppearance::describe(lua_State* lua, const LuaV2::World& world, std::string_view record,
        std::string_view ref, const LuaV2::Attributes& attributes, bool firstPerson, const Slots& slots)
    {
        StackGuard guard(lua);
        mResolve.push(lua);
        pushString(lua, record);
        pushString(lua, ref);
        auto* storage = lua_newuserdatadtor(
            lua, sizeof(Catalog), [](lua_State*, void* ptr) { std::destroy_at(static_cast<Catalog*>(ptr)); });
        std::construct_at(static_cast<Catalog*>(storage), world.mRecords);
        pushFunction<lookup>(lua, 1);
        lua_newtable(lua);
        for (const auto& [name, value] : attributes)
        {
            if (const auto* str = std::get_if<std::string>(&value))
                pushString(lua, *str);
            else if (const auto* n = std::get_if<double>(&value))
                lua_pushnumber(lua, *n);
            else
                lua_pushboolean(lua, std::get<bool>(value));
            lua_setfield(lua, -2, name.c_str());
        }
        lua_setreadonly(lua, -1, true);
        lua_pushboolean(lua, firstPerson);
        lua_newtable(lua);
        for (const auto& [slot, id] : slots)
        {
            std::string_view key(id);
            if (key.starts_with("record:"))
                key.remove_prefix(7);
            pushString(lua, key);
            lua_setfield(lua, -2, slot.c_str());
        }
        lua_setreadonly(lua, -1, true);
        call(lua, 6, 1);
        Outfit result;
        if (!lua_istable(lua, -1))
            return result;
        result.mRig = firstPerson ? &mViewRig : &mBodyRig;
        lua_rawgetfield(lua, -1, "ActorRig");
        if (!firstPerson && lua_istable(lua, -1))
        {
            const auto skeleton = meshPath(field(lua, "Skeleton"));
            if (skeleton != mDefaultSkeleton && mResources.getVFS()->exists(skeleton))
            {
                auto [it, added] = mRigs.try_emplace(skeleton);
                if (added)
                {
                    it->second.load(
                        lua, mResources, skeleton, "Poses", Misc::StringUtils::lowerCase(field(lua, "UpperBody")));
                    it->second.loadMotions(lua, mResources, Misc::StringUtils::lowerCase(field(lua, "MotionRoot")));
                }
                result.mRig = &it->second;
            }
        }
        lua_pop(lua, 1);
        const auto& head = mHead;
        result.mSymmetric = weights(lua, "Symmetric");
        result.mAsymmetric = weights(lua, "Asymmetric");
        result.mTextureWeights = weights(lua, "TextureWeights");
        const auto number = [&](const char* key) -> std::optional<float> {
            lua_rawgetfield(lua, -1, key);
            std::optional<float> value;
            if (lua_isnumber(lua, -1))
                value = static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 1);
            return value;
        };
        const auto string = [&](const char* key) {
            lua_rawgetfield(lua, -1, key);
            std::string value;
            if (lua_isstring(lua, -1))
                value = checkString(lua, -1);
            lua_pop(lua, 1);
            return value;
        };
        lua_rawgetfield(lua, -1, "Strands");
        if (lua_istable(lua, -1))
        {
            lua_pushnil(lua);
            while (lua_next(lua, -2))
            {
                luaL_checktype(lua, -1, LUA_TTABLE);
                auto& rule = result.mStrands[meshPath(checkString(lua, -2))];
                rule.mLookup = string("Lookup");
                rule.mHeightSuffix = string("HeightSuffix");
                rule.mLayerSuffix = string("LayerSuffix");
                const auto strength = [&](const char* field) {
                    const float value = number(field).value_or(0.f);
                    if (!(value >= 0 && value <= 1))
                        throw std::invalid_argument("Strand response must be between zero and one");
                    return value;
                };
                rule.mMaterial.mTransmission = strength("Transmission");
                rule.mMaterial.mHighlight = strength("Highlight");
                rule.mMaterial.mWrap = strength("Wrap");
                rule.mMaterial.mLayerStrength = strength("LayerStrength");
                lua_pop(lua, 1);
            }
        }
        lua_pop(lua, 1);
        result.mAgeSuffix = string("AgeSuffix");
        result.mMorphName = string("MorphName");
        if (!result.mMorphName.empty())
        {
            result.mMorphModel = meshPath(string("MorphModel"));
            result.mMorphAmount = number("MorphAmount").value_or(0.f);
        }
        const auto age = number("Age");
        result.mAge = age.value_or(0);
        mFaceGen.applyControls(lua, result, age, number("Gender"));
        const auto scale = weights(lua, "Scale");
        if (scale.size() == 3
            && std::all_of(scale.begin(), scale.end(), [](float v) { return std::isfinite(v) && v > 0; }))
            result.mScale = glm::dvec3(scale[0], scale[1], scale[2]);
        const auto& vfs = *mResources.getVFS();
        const auto textures = [&](const char* field, auto& table, auto key) {
            lua_rawgetfield(lua, -1, field);
            if (lua_istable(lua, -1))
            {
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    table.emplace(key(checkString(lua, -2)),
                        Misc::ResourceHelpers::correctTexturePath(Path(checkString(lua, -1)), vfs));
                    lua_pop(lua, 1);
                }
            }
            lua_pop(lua, 1);
        };
        textures("Textures", result.mTextures, [](std::string_view name) { return meshPath(name); });
        textures("Replacements", result.mReplacements,
            [&](std::string_view name) { return Misc::ResourceHelpers::correctTexturePath(Path(name), vfs); });
        const auto readTints = [&](const char* name, auto& output) {
            lua_rawgetfield(lua, -1, name);
            if (lua_istable(lua, -1))
            {
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    const auto rgb = checkInteger(lua, -1);
                    output.emplace(meshPath(checkString(lua, -2)),
                        glm::vec3((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255) / 255.f);
                    lua_pop(lua, 1);
                }
            }
            lua_pop(lua, 1);
        };
        readTints("Tints", result.mTints);
        readTints("SpecularTints", result.mSpecularTints);
        for (const auto& model : parts(lua, "Body"))
            result.mParts.push_back({ std::string(model.value()), {}, glm::mat4(1.f) });
        result.mWeaponType = static_cast<int>(number("WeaponType").value_or(-1));
        lua_rawgetfield(lua, -1, "Sockets");
        lua_pushnil(lua);
        while (lua_next(lua, -2))
        {
            const auto model = meshPath(checkString(lua, -2));
            result.mSockets.emplace(model,
                Socket{ Misc::StringUtils::lowerCase(field(lua, "Rest")),
                    Misc::StringUtils::lowerCase(field(lua, "FixedBranch")) });
            result.mParts.push_back(
                { std::string(model.value()), Misc::StringUtils::lowerCase(field(lua, "Active")), glm::mat4(1.f) });
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        auto faces = parts(lua, "Head");
        std::erase_if(faces, [&](const auto& file) { return !mResources.getVFS()->exists(file); });
        if (faces.empty())
            return result;
        glm::mat4 offset(1.f);
        // Rigid attachments share the neutral face mesh's local coordinate system.
        const auto reference = string("HeadReference");
        const auto face = mResources.getNifFileManager()->get(
            !reference.empty() && mResources.getVFS()->exists(meshPath(reference)) ? meshPath(reference)
                                                                                   : faces.front());
        for (const auto& entry : face->mRecords)
        {
            const auto* skin = dynamic_cast<const Nif::NiSkinInstance*>(entry.get());
            if (!skin || skin->mData.empty())
                continue;
            for (size_t i = 0; i < skin->mBones.size() && i < skin->mData->mBones.size(); ++i)
                if (!skin->mBones[i].empty() && Misc::StringUtils::lowerCase(skin->mBones[i]->mName) == head)
                    offset = skin->mData->mBones[i].mTransform.matrix();
            break;
        }
        for (const auto& model : faces)
            result.mParts.push_back({ std::string(model.value()), head, offset });
        return result;
    }

    void ActorAppearance::applyStrands(Render::Surface& surface, const StrandRule& rule)
    {
        if (!surface.mBase)
            return;
        auto material = std::make_shared<Render::StrandMaterial>(rule.mMaterial);
        const auto& vfs = *mResources.getVFS();
        const Path base(surface.mBase->mName);
        const auto companion = [&](const std::string& suffix) {
            if (suffix.empty())
                return Path{};
            Path result(base.parent());
            result /= std::string(base.stem()) + suffix;
            result.append(base.extension());
            return result;
        };
        const auto load = [&](const Path& name) -> Render::TexturePtr {
            if (name.value().empty() || !vfs.exists(name))
                return {};
            return mResources.getImageManager()->getImage(name);
        };
        try
        {
            material->mLookup = load(Path(rule.mLookup));
            const auto height = companion(rule.mHeightSuffix), layer = companion(rule.mLayerSuffix);
            auto [it, inserted] = mStrandDetails.try_emplace({ height, layer });
            if (inserted)
            {
                const auto relief = load(height), detail = load(layer);
                it->second = Render::packStrandDetail(relief.get(), detail.get());
                Log(Debug::Verbose) << "Strand material " << base.value() << " lookup=" << bool(material->mLookup)
                                    << " height=" << bool(relief) << " layer=" << bool(detail);
            }
            material->mDetail = it->second;
        }
        catch (const std::exception& error)
        {
            Log(Debug::Warning) << "Ignoring optional strand maps for " << base.value() << ": " << error.what();
        }
        surface.mStrands = std::move(material);
    }

    size_t ActorAppearance::allocate()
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

    void ActorAppearance::release(size_t index)
    {
        mParent.mNodes[index] = {};
        mFree.push_back(index);
    }

    // Restrict a skinned garment to policy-selected joint subtrees. Never mutate the world mesh.
    bool ActorAppearance::restrictViewMesh(Part& part) const
    {
        if (!part.mMesh->mSkin || mViewBones.empty())
            return true;
        const auto& skin = *part.mMesh->mSkin;
        std::vector<bool> included(part.mMesh->mPositions.size());
        for (const auto& [weights, vertices] : skin.mInfluences)
        {
            const bool visible = std::any_of(weights.begin(), weights.end(), [&](const auto& entry) {
                return entry.second > 0 && mViewBones.contains(skin.mBones.at(entry.first).mName);
            });
            if (visible)
                for (const auto index : vertices)
                    included.at(index) = true;
        }
        const auto& indices = part.mMesh->mIndices;
        std::vector<unsigned> filtered;
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
            if (included.at(indices[i]) && included.at(indices[i + 1]) && included.at(indices[i + 2]))
                filtered.insert(filtered.end(), indices.begin() + i, indices.begin() + i + 3);
        if (filtered.empty())
            return false;
        if (indices.size() != filtered.size())
        {
            auto copy = std::make_shared<Render::Mesh>(*part.mMesh);
            copy->mIndices = std::move(filtered);
            part.mMesh = std::move(copy);
        }
        return true;
    }

    void ActorAppearance::create(Actor& actor, const Outfit& outfit, std::string_view record)
    {
        actor.mRig = outfit.mRig ? outfit.mRig : &mBodyRig;
        const auto& rig = *actor.mRig;
        const auto& mBones = rig.mBones;
        const auto& mJoints = rig.mJoints;
        actor.mWeaponType = outfit.mWeaponType;
        actor.mRoot = allocate();
        mParent.mRoots.push_back(actor.mRoot);
        actor.mWorld.resize(mJoints.size());
        for (const auto& joint : mJoints)
            actor.mLocal.push_back(joint.mBind);
        actor.mScale = outfit.mScale;
        for (const auto& attachment : outfit.mParts)
        {
            Path path(attachment.mModel);
            if (!mResources.getVFS()->exists(path))
            {
                Log(Debug::Warning) << "Missing actor attachment " << path.value();
                continue;
            }
            auto it = mTemplates.find(path);
            if (it == mTemplates.end())
                it = mTemplates.emplace(path, loadParts(mResources, path)).first;
            auto parts = it->second;
            if (!attachment.mJoint.empty())
                mFaceGen.shape(parts, path, outfit, record);
            const auto& vfs = *mResources.getVFS();
            const auto replace = [&](Part& part, const Path& texturePath) {
                const auto map = Nif::variantNormal(texturePath);
                part.mSurface.mBase = mResources.getImageManager()->getImage(texturePath);
                part.mSurface.mNormal
                    = map != texturePath && vfs.exists(map) ? mResources.getImageManager()->getImage(map) : nullptr;
            };
            if (const auto tex = outfit.mTextures.find(path); tex != outfit.mTextures.end() && vfs.exists(tex->second))
            {
                for (auto& part : parts)
                    replace(part, tex->second);
                if (!attachment.mJoint.empty())
                    mFaceGen.complexion(parts, path, tex->second, outfit);
            }
            else if (!outfit.mReplacements.empty())
            {
                for (auto& part : parts)
                {
                    if (!part.mSurface.mBase)
                        continue;
                    const auto sub = outfit.mReplacements.find(Path(part.mSurface.mBase->mName));
                    if (sub != outfit.mReplacements.end() && vfs.exists(sub->second))
                        replace(part, sub->second);
                }
            }
            for (auto& part : parts)
            {
                if (actor.mFirstPerson && attachment.mJoint.empty() && !restrictViewMesh(part))
                    continue;
                auto& colors = *part.mSurface.mColors;
                if (part.mVariants && part.mSurface.mNormal)
                    colors.mVertexMode = 2;
                else if (part.mUnlit && colors.mVertexMode == 2)
                    colors.mVertexMode = 0;
                Nif::applyMaterialRules(colors.mDiffuse, colors.mAmbient, colors.mSpecular, part.mVariants,
                    bool(part.mSurface.mNormal), part.mUnlit);
                if (const auto tint = outfit.mTints.find(path); tint != outfit.mTints.end())
                {
                    colors.mVertexMode = 0;
                    colors.mDiffuse = glm::vec4(tint->second, colors.mDiffuse.w);
                    colors.mAmbient = glm::vec4(tint->second, colors.mAmbient.w);
                }
                if (const auto tint = outfit.mSpecularTints.find(path); tint != outfit.mSpecularTints.end())
                    colors.mSpecular *= glm::vec4(tint->second, 1.f);
                if (const auto rule = outfit.mStrands.find(path); rule != outfit.mStrands.end())
                    applyStrands(part.mSurface, rule->second);
                const auto bone = mBones.find(attachment.mJoint.empty() ? part.mParentBone : attachment.mJoint);
                if (!part.mMesh->mSkin && !attachment.mJoint.empty() && bone == mBones.end())
                    continue;
                const auto socket = outfit.mSockets.find(path);
                const bool movable = socket != outfit.mSockets.end();
                const bool fixed
                    = movable && std::ranges::find(part.mBranch, socket->second.mFixedBranch) != part.mBranch.end();
                if (fixed && (actor.mFirstPerson || !mBones.contains(socket->second.mRest)))
                    continue;
                auto& link = actor.mParts.emplace_back();
                if (movable)
                {
                    if (const auto rest = mBones.find(socket->second.mRest); rest != mBones.end())
                        link.mRest = rest->second;
                    link.mPoseOnly = actor.mFirstPerson || link.mRest == Render::NoParent;
                }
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
                    link.mSocket = fixed ? link.mRest : bone->second;
                    link.mOffset = attachment.mJoint.empty() ? part.mBind : attachment.mOffset * part.mSocketBind;
                }
            }
        }
    }
}
