#include "interioractors.hpp"

#include "../mwluav2/classes/services/cameraservice.hpp"
#include <components/debug/debuglog.hpp>
#include <components/lua/binding.hpp>
#include <components/luav2/movementtypes.hpp>
#include <components/luav2/recordcatalog.hpp>
#include <components/luav2/recordservice.hpp>
#include <components/luav2/world.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/egm.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/facegen.hpp>
#include <components/nif/locomotion.hpp>
#include <components/nif/materialrules.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/render/actormotion.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <utility>
#include <set>

namespace MWRender
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using Path = VFS::Path::Normalized;
        struct StrandRule
        {
            std::string mLookup, mHeightSuffix, mLayerSuffix;
            Render::StrandMaterial mMaterial;
        };

        using Slots = std::map<std::string, std::string>;

        struct Socket
        {
            std::string mRest;
            std::string mFixedBranch;
        };

        struct Rig;

        struct Outfit
        {
            const Rig* mRig = nullptr;
            int mWeaponType = -1;
            std::map<Path, Socket> mSockets;
            std::vector<Render::Attachment> mParts;
            std::map<Path, Path> mTextures, mReplacements;
            std::map<Path, StrandRule> mStrands;
            std::map<Path, glm::vec3> mTints, mSpecularTints;
            std::vector<float> mSymmetric, mAsymmetric, mTextureWeights;
            std::string mAgeSuffix, mMorphName;
            Path mMorphModel;
            float mAge = 0, mMorphAmount = 0;
            glm::dvec3 mScale{ 1. };
        };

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

        struct Part
        {
            std::vector<std::string> mBranch;
            std::string mParentBone;
            std::shared_ptr<const Render::Mesh> mMesh;
            Render::Surface mSurface;
            bool mVariants = false;
            bool mUnlit = false;
            glm::mat4 mSocketBind{ 1.f };
            glm::mat4 mBind{ 1.f };
        };

        struct Instance
        {
            size_t mNode;
            bool mPoseOnly = false;
            size_t mRest = Render::NoParent;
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

        struct Rig
        {
            std::vector<Render::Joint> mJoints;
            std::map<std::string, size_t, std::less<>> mBones;
            std::map<std::string, Nif::ActorClip, std::less<>> mPoses;
            std::vector<bool> mOverlay;
            std::map<std::string, Nif::LocomotionClip, std::less<>> mMotions;
            std::map<std::string, std::vector<std::pair<float, std::string>>, std::less<>> mKeys;
            RegistryRef mAvailable;

            void loadMotions(lua_State* lua, Resource::ResourceSystem& resources, const std::string& root,
                const char* fieldName = "Motions")
            {
                lua_rawgetfield(lua, -1, fieldName);
                if (lua_isnil(lua, -1))
                {
                    lua_pop(lua, 1);
                    lua_newtable(lua);
                }
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    const std::string name(checkString(lua, -2));
                    const auto path = asset(checkString(lua, -1));
                    if (resources.getVFS()->exists(path))
                    {
                        try
                        {
                            mMotions[name].load(resources.getNifFileManager()->get(path), root);
                        }
                        catch (const std::exception& error)
                        {
                            mMotions.erase(name);
                            Log(Debug::Warning) << "Skipping motion " << path.value() << ": " << error.what();
                        }
                    }
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
                mMotions.try_emplace("Idle");
                lua_newtable(lua);
                for (const auto& [name, clip] : mMotions)
                {
                    lua_pushboolean(lua, true);
                    lua_setfield(lua, -2, name.c_str());
                }
                for (const auto& [name, clip] : mPoses)
                {
                    lua_pushboolean(lua, true);
                    lua_setfield(lua, -2, name.c_str());
                }
                lua_setreadonly(lua, -1, true);
                mAvailable = RegistryRef(lua, -1);
                lua_pop(lua, 1);
            }

            void load(lua_State* lua, Resource::ResourceSystem& resources, const Path& skeleton, const char* poses,
                std::string_view upper)
            {
                auto& files = *resources.getNifFileManager();
                mJoints = Nif::describeSkeleton(*files.get(skeleton));
                for (size_t i = 0; i < mJoints.size(); ++i)
                {
                    const auto name = Misc::StringUtils::lowerCase(mJoints[i].mName);
                    mBones.emplace(name, i);
                    const auto parent = mJoints[i].mParent;
                    mOverlay.push_back(upper.empty() || name == upper || (parent < i && mOverlay[parent]));
                }
                lua_rawgetfield(lua, -1, poses);
                lua_pushnil(lua);
                while (lua_next(lua, -2))
                {
                    const std::string name(checkString(lua, -2));
                    const auto path = asset(checkString(lua, -1));
                    if (resources.getVFS()->exists(path))
                    {
                        try
                        {
                            auto& clip = mPoses[name];
                            clip.load(files.get(path));
                            for (const auto& record : clip.mFile->mRecords)
                                if (const auto* keys = dynamic_cast<const Nif::NiTextKeyExtraData*>(record.get()))
                                    for (const auto& key : keys->mList)
                                        mKeys[name].emplace_back(key.mTime - clip.mStart, key.mText);
                        }
                        catch (const std::exception& error)
                        {
                            mPoses.erase(name);
                            Log(Debug::Warning) << "Skipping pose " << path.value() << ": " << error.what();
                        }
                    }
                    lua_pop(lua, 1);
                }
                lua_pop(lua, 1);
            }
        };

        struct Actor
        {
            const Rig* mRig = nullptr;
            bool mFirstPerson = false;
            bool mAttached = false;
            bool mOverlayFinished = false;
            bool mMotionFinished = false;
            float mElapsed = 0;
            double mDistance = 0;
            double mRotation = 0;
            double mForward = 0;
            double mRight = 0;
            Slots mSlots;
            int mWeaponType = -1;
            std::string mOverlay;
            float mRaise = 0;
            float mOverlayTime = 0;
            size_t mRoot = Render::NoParent;
            glm::dvec3 mScale{ 1. };
            LuaV2::Attributes mAppearance;
            Render::ActorMotion mMotion;
            std::vector<glm::mat4> mBlendFrom;
            std::string mAction;
            double mSpeed = 0;
            double mTurn = 0;
            float mBlend = 1;
            bool mDistanceDriven = false;
            std::vector<glm::mat4> mLocal, mWorld;
            std::vector<Instance> mParts;
            float mTime = 0;
        };
    }

    struct InteriorActors::Impl
    {
        Resource::ResourceSystem& mResources;
        Render::Hierarchy& mParent;
        size_t mPreviewLight = Render::NoParent;
        std::uint64_t mNextId = 1;
        std::vector<size_t> mFree;
        Rig mBodyRig, mViewRig;
        std::map<Path, Rig> mRigs;
        Path mDefaultSkeleton;
        RegistryRef mOnKey;
        double mUpdateDistance = 0;
        float mUpdateInterval = 0;
        glm::dvec3 mViewOffset{};
        float mLower = 0;
        float mViewScale = 1;
        std::vector<std::string> mAppearanceKeys;
        std::set<std::string, std::less<>> mViewBones;
        RegistryRef mSelectPose;
        std::map<Path, std::vector<Part>> mTemplates;
        std::optional<Nif::FaceControls> mControls;
        std::map<std::pair<Path, Path>, Render::TexturePtr> mStrandDetails;
        std::map<Path, Nif::TextureBasis> mBases;
        RegistryRef mResolve;
        std::string mHead;
        RegistryRef mSelectMotion;
        double mSnapDistance = 0;
        float mBlendSeconds = 0;
        std::map<std::string, Actor> mActors;

        Impl(Resource::ResourceSystem& resources, Render::Hierarchy& parent)
            : mResources(resources)
            , mParent(parent)
        {
        }

        Outfit describe(lua_State* lua, const LuaV2::World& world, std::string_view record, std::string_view ref,
            const LuaV2::Attributes& attributes, bool firstPerson, const Slots& slots)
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
            lua_rawgetfield(lua, -1, "Rig");
            if (!firstPerson && lua_istable(lua, -1))
            {
                const auto skeleton = asset(field(lua, "Skeleton"));
                if (skeleton != mDefaultSkeleton && mResources.getVFS()->exists(skeleton))
                {
                    auto [it, added] = mRigs.try_emplace(skeleton);
                    if (added)
                    {
                        it->second.load(lua, mResources, skeleton, "Poses",
                            Misc::StringUtils::lowerCase(field(lua, "UpperBody")));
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
                    auto& rule = result.mStrands[asset(checkString(lua, -2))];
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
                result.mMorphModel = asset(string("MorphModel"));
                result.mMorphAmount = number("MorphAmount").value_or(0.f);
            }
            const auto age = number("Age");
            result.mAge = age.value_or(0);
            if (mControls && !result.mTextureWeights.empty() && !result.mSymmetric.empty())
            {
                Nif::FaceControls::Sliders sliders;
                lua_rawgetfield(lua, -1, "Controls");
                if (lua_istable(lua, -1))
                {
                    lua_pushnil(lua);
                    while (lua_next(lua, -2))
                    {
                        sliders.emplace(checkString(lua, -2), static_cast<float>(checkNumber(lua, -1)));
                        lua_pop(lua, 1);
                    }
                }
                lua_pop(lua, 1);
                try
                {
                    result.mAge
                        = mControls->apply(result.mSymmetric, result.mTextureWeights, sliders, age, number("Gender"));
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Ignoring face controls: " << error.what();
                }
            }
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
            textures("Textures", result.mTextures, [](std::string_view name) { return asset(name); });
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
                        output.emplace(asset(checkString(lua, -2)),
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
                const auto model = asset(checkString(lua, -2));
                result.mSockets.emplace(model, Socket{ Misc::StringUtils::lowerCase(field(lua, "Rest")),
                    Misc::StringUtils::lowerCase(field(lua, "FixedBranch")) });
                result.mParts.push_back({ std::string(model.value()),
                    Misc::StringUtils::lowerCase(field(lua, "Active")), glm::mat4(1.f) });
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
                !reference.empty() && mResources.getVFS()->exists(asset(reference)) ? asset(reference) : faces.front());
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

        void shape(std::vector<Part>& parts, const Path& path, const Outfit& outfit, std::string_view id)
        {
            const auto& symmetric = outfit.mSymmetric;
            const auto& asymmetric = outfit.mAsymmetric;
            if (symmetric.empty() && asymmetric.empty())
                return;
            auto name = std::string(path.value());
            if (const auto dot = name.rfind('.'); dot != std::string::npos)
                name.resize(dot);
            const Path file(name + ".egm");
            if (!mResources.getVFS()->exists(file))
                return;
            try
            {
                auto input = mResources.getVFS()->get(file);
                std::string tri(file.value());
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
                    if (path == outfit.mMorphModel && metadata)
                    {
                        metadata->clear();
                        metadata->seekg(0);
                        if (Nif::applyTriMorph(*metadata, outfit.mMorphName, outfit.mMorphAmount, copy->mPositions))
                            Log(Debug::Verbose) << "Actor detail " << outfit.mMorphName << " " << outfit.mMorphAmount;
                    }
                    if (outfit.mStrands.contains(path))
                        Render::adjustMorphNormals(*copy, positions);
                    part.mMesh = std::move(copy);
                    Log(Debug::Verbose) << "Actor morph " << id << " " << file.value() << " vertices "
                                        << offsets.size();
                    return;
                }
                Log(Debug::Warning) << "No matching mesh for " << file.value();
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Skipping " << file.value() << ": " << error.what();
            }
        }

        void complexion(std::vector<Part>& parts, const Path& model, const Path& texturePath, const Outfit& outfit)
        {
            if (parts.empty() || outfit.mTextureWeights.empty())
                return;
            const auto& vfs = *mResources.getVFS();
            const auto sidecar = Path(std::string(model.value()).substr(0, model.value().rfind('.')) + ".egt");
            if (!vfs.exists(sidecar))
                return;
            try
            {
                auto it = mBases.find(sidecar);
                if (it == mBases.end())
                    it = mBases.emplace(sidecar, Nif::TextureBasis::read(*vfs.get(sidecar))).first;
                auto* images = mResources.getImageManager();
                Render::TexturePtr detail, normal;
                if (!outfit.mAgeSuffix.empty() && std::isfinite(outfit.mAge) && outfit.mAge > 0)
                {
                    const int decade = static_cast<int>(std::round(std::clamp(outfit.mAge, 10.f, 60.f) / 10)) * 10;
                    const auto prefix = std::string(texturePath.value()).substr(0, texturePath.value().rfind('.'))
                        + outfit.mAgeSuffix + std::to_string(decade);
                    const Path diffuse(prefix + ".dds"), map(prefix + "_n.dds");
                    if (vfs.exists(diffuse))
                        detail = images->getImage(diffuse);
                    if (vfs.exists(map))
                        normal = images->getImage(map);
                }
                auto mixed = it->second.compose(*parts.front().mSurface.mBase, outfit.mTextureWeights, detail.get());
                for (auto& part : parts)
                {
                    part.mSurface.mBase = mixed;
                    if (normal)
                        part.mSurface.mNormal = normal;
                }
                Log(Debug::Verbose) << "Actor texture " << sidecar.value() << " age=" << outfit.mAge
                                    << " detail=" << bool(detail);
            }
            catch (const std::exception& error)
            {
                Log(Debug::Warning) << "Ignoring " << sidecar.value() << ": " << error.what();
            }
        }

        void applyStrands(Render::Surface& surface, const StrandRule& rule)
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

        // Restrict a skinned garment to policy-selected joint subtrees. Never mutate the world mesh.
        bool restrictViewMesh(Part& part) const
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

        void create(Actor& actor, const Outfit& outfit, std::string_view record)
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
                    shape(parts, path, outfit, record);
                const auto& vfs = *mResources.getVFS();
                const auto replace = [&](Part& part, const Path& texturePath) {
                    const auto map = Nif::variantNormal(texturePath);
                    part.mSurface.mBase = mResources.getImageManager()->getImage(texturePath);
                    part.mSurface.mNormal
                        = map != texturePath && vfs.exists(map) ? mResources.getImageManager()->getImage(map) : nullptr;
                };
                if (const auto tex = outfit.mTextures.find(path);
                    tex != outfit.mTextures.end() && vfs.exists(tex->second))
                {
                    for (auto& part : parts)
                        replace(part, tex->second);
                    if (!attachment.mJoint.empty())
                        complexion(parts, path, tex->second, outfit);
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
                    const bool fixed = movable
                        && std::ranges::find(part.mBranch, socket->second.mFixedBranch) != part.mBranch.end();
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

        void pose(lua_State* lua, Actor& actor, const Render::ActorMotion::Step& step, float dt,
            bool running, std::string_view stance, bool blocking, bool sneaking = false, bool grounded = true,
            double vertical = 0, double depth = 0)
        {
            const auto& rig = *actor.mRig;
            const auto& mBones = rig.mBones;
            const auto& mJoints = rig.mJoints;
            StackGuard guard(lua);
            mSelectPose.push(lua);
            pushString(lua, stance);
            lua_pushboolean(lua, blocking);
            lua_pushinteger(lua, actor.mWeaponType);
            pushString(lua, actor.mOverlay);
            lua_pushboolean(lua, actor.mOverlayFinished);
            rig.mAvailable.push(lua);
            call(lua, 6, 4);
            std::string overlay;
            if (!lua_isnil(lua, -4) && rig.mPoses.contains(checkString(lua, -4)))
                overlay = checkString(lua, -4);
            const bool loop = checkBoolean(lua, -3);
            const int priority = checkInteger(lua, -2);
            const bool upper = checkString(lua, -1) == "Upper";
            const bool active = !overlay.empty();
            if (actor.mFirstPerson)
            {
                actor.mRaise = std::clamp(actor.mRaise + (overlay.empty() ? -dt : dt) / mBlendSeconds, 0.f, 1.f);
                if (overlay.empty())
                    overlay = actor.mOverlay;
            }
            const bool changed = actor.mOverlay != overlay;
            if (changed)
            {
                actor.mOverlay = overlay;
                actor.mOverlayTime = 0;
                actor.mOverlayFinished = false;
                if (loop || !active)
                    actor.mAttached = active;
            }

            // Filter velocity for gait selection only. The stride clock uses real displayed distance.
            const double response = dt > 0 ? 1 - std::exp(-2 * dt / mBlendSeconds) : 0;
            if (step.mReset)
                actor.mSpeed = actor.mTurn = 0;
            else if (dt > 0)
            {
                actor.mSpeed = std::lerp(actor.mSpeed, step.mDistance / dt, response);
                actor.mTurn = std::lerp(actor.mTurn, step.mTurn / dt, response);
            }

            mSelectMotion.push(lua);
            lua_pushnumber(lua, actor.mSpeed);
            lua_pushnumber(lua, actor.mTurn);
            pushString(lua, actor.mAction);
            lua_pushboolean(lua, running);
            lua_pushnumber(lua, actor.mForward);
            lua_pushnumber(lua, actor.mRight);
            lua_pushboolean(lua, sneaking);
            lua_pushboolean(lua, grounded);
            lua_pushnumber(lua, vertical);
            lua_pushnumber(lua, depth);
            lua_pushboolean(lua, actor.mMotionFinished);
            rig.mAvailable.push(lua);
            pushString(lua, stance);
            lua_pushinteger(lua, actor.mWeaponType);
            lua_pushboolean(lua, actor.mFirstPerson);
            call(lua, 15, 4);
            const auto& clips = rig.mMotions;
            const auto selected = checkString(lua, -4);
            const std::string_view action = clips.contains(selected) ? selected : std::string_view("Idle");
            const auto& clip = clips.find(action)->second;
            const bool driven = checkBoolean(lua, -3) && clip.mStride > 0;
            const bool cycle = checkBoolean(lua, -2);
            const int motionPriority = lua_isnil(lua, -1) ? 0 : checkInteger(lua, -1);
            const bool newMotion = actor.mAction != action;
            if (step.mReset || changed || newMotion)
            {
                const bool transition = !step.mReset && !actor.mAction.empty();
                if (transition)
                    actor.mBlendFrom = actor.mLocal;
                actor.mBlend = transition ? 0.f : 1.f;
                // Keep foot phase when changing between distance-driven cycles.
                if (transition && newMotion && driven && actor.mDistanceDriven)
                    actor.mTime *= clip.mClip.mDuration / clips.at(actor.mAction).mClip.mDuration;
                else if (step.mReset || newMotion)
                    actor.mTime = 0;
                actor.mAction = action;
                actor.mMotionFinished = false;
            }
            actor.mDistanceDriven = driven;
            const auto duration = clip.mClip.mDuration;
            const double advance = driven ? step.mDistance * duration / (clip.mStride * actor.mScale.y) : dt;
            actor.mMotionFinished = !cycle && actor.mTime + advance >= duration;
            actor.mTime = cycle ? static_cast<float>(std::fmod(actor.mTime + advance, duration))
                                : std::min(float(actor.mTime + advance), std::nextafter(duration, 0.f));
            actor.mBlend = std::min(1.f, actor.mBlend + dt / mBlendSeconds);

            for (size_t i = 0; i < mJoints.size(); ++i)
                actor.mLocal[i] = mJoints[i].mBind;
            if (!actor.mFirstPerson || motionPriority > 0)
            {
                for (const auto& [name, channel] : clip.mClip.mTracks)
                {
                    if (const auto bone = mBones.find(name); bone != mBones.end())
                    {
                        auto& local = actor.mLocal[bone->second];
                        local = clip.sample(channel, actor.mTime, local);
                    }
                }
            }
            if (!actor.mOverlay.empty())
            {
                const auto& pose = rig.mPoses.at(actor.mOverlay);
                const float next = actor.mOverlayTime + dt;
                if (const auto keys = rig.mKeys.find(actor.mOverlay); !actor.mOverlayFinished && keys != rig.mKeys.end())
                {
                    for (const auto& [time, event] : keys->second)
                    {
                        if (time < actor.mOverlayTime || time >= next)
                            continue;
                        mOnKey.push(lua);
                        pushString(lua, event);
                        pushString(lua, actor.mOverlay);
                        call(lua, 2, 1);
                        if (lua_isboolean(lua, -1))
                            actor.mAttached = checkBoolean(lua, -1);
                        lua_pop(lua, 1);
                    }
                }
                actor.mOverlayFinished = !loop && next >= pose.mDuration;
                actor.mOverlayTime = loop ? std::fmod(next, pose.mDuration)
                                          : std::min(next, std::nextafter(pose.mDuration, 0.f));
                for (const auto& [name, channel] : pose.mTracks)
                {
                    const auto bone = mBones.find(name);
                    if (bone == mBones.end() || (upper && !rig.mOverlay[bone->second])
                        || (priority < motionPriority && clip.mClip.mTracks.contains(name)))
                        continue;
                    auto& local = actor.mLocal[bone->second];
                    local = pose.sample(channel, actor.mOverlayTime, local);
                }
            }
            if (actor.mBlend < 1)
                for (size_t i = 0; i < mJoints.size(); ++i)
                    actor.mLocal[i] = Render::blendJoint(actor.mBlendFrom[i], actor.mLocal[i], actor.mBlend);
            for (size_t i = 0; i < mJoints.size(); ++i)
            {
                const auto parent = mJoints[i].mParent;
                actor.mWorld[i] = parent == Render::NoParent ? actor.mLocal[i] : actor.mWorld[parent] * actor.mLocal[i];
            }
            for (const auto& part : actor.mParts)
            {
                auto& node = mParent.mNodes[part.mNode];
                if (part.mPoseOnly)
                    node.mMask = actor.mAttached ? ~0u : 0u;
                if (const auto& skin = node.mMesh->mSkin)
                    skin->palette(node.mDeformation->mPose, [&](size_t i) {
                        return part.mJoints[i] == Render::NoParent ? nullptr : &actor.mWorld[part.mJoints[i]];
                    });
                else if (part.mSocket != Render::NoParent)
                {
                    const auto joint = !actor.mAttached && part.mRest != Render::NoParent
                        ? part.mRest : part.mSocket;
                    node.mLocal = actor.mWorld[joint] * part.mOffset;
                }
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
        lua_rawgetfield(lua, -1, "FaceControls");
        if (lua_isstring(lua, -1))
        {
            const Path path(checkString(lua, -1));
            if (resources.getVFS()->exists(path))
                try
                {
                    mImpl->mControls = Nif::FaceControls::read(*resources.getVFS()->get(path));
                }
                catch (const std::exception& error)
                {
                    Log(Debug::Warning) << "Ignoring " << path.value() << ": " << error.what();
                }
        }
        lua_pop(lua, 1);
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
        mImpl->mDefaultSkeleton = skeleton;
        mImpl->mBodyRig.load(lua, resources, skeleton, "Poses", Misc::StringUtils::lowerCase(field(lua, "UpperBody")));
        mImpl->mViewRig.load(lua, resources, asset(field(lua, "ViewSkeleton")), "ViewPoses", {});
        const auto offset = weights(lua, "ViewOffset");
        if (offset.size() != 3)
            throw std::invalid_argument("Expected a view model offset");
        mImpl->mViewOffset = { offset[0], offset[1], offset[2] };
        lua_rawgetfield(lua, -1, "SelectPose");
        mImpl->mSelectPose = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        const auto root = Misc::StringUtils::lowerCase(field(lua, "MotionRoot"));
        const auto positive = [&](const char* key) {
            lua_rawgetfield(lua, -1, key);
            const float value = static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 1);
            if (!std::isfinite(value) || value <= 0)
                throw std::invalid_argument(std::string("Invalid actor motion parameter: ") + key);
            return value;
        };
        mImpl->mLower = positive("ViewLower");
        mImpl->mViewScale = positive("ViewScale");
        lua_rawgetfield(lua, -1, "AppearanceKeys");
        for (int i = 1; i <= lua_objlen(lua, -1); ++i)
        {
            lua_rawgeti(lua, -1, i);
            mImpl->mAppearanceKeys.emplace_back(checkString(lua, -1));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "ViewBones");
        for (int i = 1; i <= lua_objlen(lua, -1); ++i)
        {
            lua_rawgeti(lua, -1, i);
            mImpl->mViewBones.insert(Misc::StringUtils::lowerCase(std::string(checkString(lua, -1))));
            lua_pop(lua, 1);
        }
        lua_pop(lua, 1);
        for (const auto& joint : mImpl->mViewRig.mJoints)
            if (joint.mParent != Render::NoParent && mImpl->mViewBones.contains(
                    Misc::StringUtils::lowerCase(mImpl->mViewRig.mJoints[joint.mParent].mName)))
                mImpl->mViewBones.insert(Misc::StringUtils::lowerCase(joint.mName));
        mImpl->mBlendSeconds = positive("BlendSeconds");
        mImpl->mSnapDistance = positive("SnapDistance");
        mImpl->mBodyRig.loadMotions(lua, resources, root);
        mImpl->mViewRig.loadMotions(lua, resources, root, "ViewMotions");
        mImpl->mUpdateDistance = positive("UpdateDistance");
        mImpl->mUpdateInterval = positive("UpdateInterval");
        lua_rawgetfield(lua, -1, "OnKey");
        mImpl->mOnKey = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        lua_rawgetfield(lua, -1, "SelectMotion");
        if (!lua_isfunction(lua, -1))
            throw std::invalid_argument("Expected an actor motion selector");
        mImpl->mSelectMotion = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        mImpl->mHead = head;
        lua_rawgetfield(lua, -1, "Resolve");
        if (!lua_isfunction(lua, -1))
            throw std::invalid_argument("Expected an actor presentation resolver");
        mImpl->mResolve = RegistryRef(lua, -1);
    }

    InteriorActors::~InteriorActors() = default;

    void InteriorActors::update(lua_State* lua, const LuaV2::World& replica, std::string_view cell,
        std::string_view local, float dt, double snapshotInterval, const glm::dmat4& camera, glm::dvec3 feet, double yaw,
        const LuaV2::Movement& movement, bool showBody, bool grounded, float verticalVelocity)
    {
        auto& view = *mImpl;
        const auto* preview = LuaV2::CameraService::preview(lua);
        // A camera-relative light belongs to this client view, independent of outfit rebuilds.
        if (preview && preview->mLight)
        {
            if (view.mPreviewLight == Render::NoParent)
            {
                view.mPreviewLight = view.allocate();
                view.mParent.mRoots.push_back(view.mPreviewLight);
            }
            const auto& light = *preview->mLight;
            auto& node = view.mParent.mNodes[view.mPreviewLight];
            node.mLocal = glm::translate(camera, glm::dvec3(light.mOffset));
            node.mLight = Render::PointLight{ glm::vec4(light.mColor, 1.f), light.mRadius };
        }
        else if (view.mPreviewLight != Render::NoParent)
        {
            std::erase(view.mParent.mRoots, view.mPreviewLight);
            view.release(view.mPreviewLight);
            view.mPreviewLight = Render::NoParent;
        }
        const auto release = [&](const Actor& actor) {
            for (const auto& part : actor.mParts)
                view.release(part.mNode);
            std::erase(view.mParent.mRoots, actor.mRoot);
            view.release(actor.mRoot);
        };
        double water = -std::numeric_limits<double>::infinity();
        if (const auto region = replica.find(cell))
            if (const auto it = region->mState.mAttributes.find("WaterLevel"); it != region->mState.mAttributes.end())
                if (const auto* level = std::get_if<double>(&it->second))
                    water = *level;
        std::set<std::string_view> visible;
        for (const auto& [id, node] : replica.actors())
        {
            const auto& state = node->mState;
            const auto disabled = state.mAttributes.find("Disabled");
            if (state.mParent != cell
                || (disabled != state.mAttributes.end() && disabled->second == LuaV2::Value(true)))
                continue;
            const auto ref = state.mAttributes.find("ReferenceId");
            const auto* key = ref == state.mAttributes.end() ? nullptr : std::get_if<std::string>(&ref->second);
            if (!key && state.mKind != LuaV2::Kind::Actor)
                continue;
            const bool portrait = id == local && preview;
            const bool firstPerson = id == local && !portrait && !showBody;
            const auto& attributes = portrait ? preview->mAttributes : state.mAttributes;
            const auto flag = [&](std::string_view name) {
                const auto it = attributes.find(name);
                return it != attributes.end() && it->second == LuaV2::Value(true);
            };
            const auto stanceIt = attributes.find("Stance");
            const auto* remote = stanceIt == attributes.end() ? nullptr : std::get_if<std::string>(&stanceIt->second);
            const std::string_view stance = id == local
                ? (!portrait && movement.mStance == LuaV2::Stance::Weapon ? "Weapon" : "Nothing")
                : (remote ? std::string_view(*remote) : "Nothing");
            if (firstPerson && stance == "Nothing")
            {
                const auto it = view.mActors.find(id);
                if (it == view.mActors.end() || !it->second.mFirstPerson || it->second.mRaise <= 0)
                    continue;
            }
            visible.insert(id);
            auto [it, added] = view.mActors.try_emplace(id);
            auto& actor = it->second;
            // Replicated motion and vitals must not invalidate a player's skinned outfit.
            const auto changed = [&](const std::string& name) {
                const auto before = actor.mAppearance.find(name);
                const auto after = attributes.find(name);
                if (before == actor.mAppearance.end())
                    return after != attributes.end();
                return after == attributes.end() || before->second != after->second;
            };
            static const Slots empty;
            const auto gear = replica.find("equipment:" + id);
            const auto& slots = gear ? gear->mState.mSlots : empty;
            if (added || actor.mFirstPerson != firstPerson || actor.mSlots != slots
                || std::any_of(view.mAppearanceKeys.begin(), view.mAppearanceKeys.end(), changed))
            {
                if (!added)
                {
                    const float time = actor.mTime;
                    release(actor);
                    actor = {};
                    actor.mTime = time;
                }
                actor.mFirstPerson = firstPerson;
                actor.mSlots = slots;
                actor.mAppearance = attributes;
                auto record = std::string_view(state.mRecord);
                if (record.starts_with("record:"))
                    record.remove_prefix(7);
                const auto outfit = view.describe(
                    lua, replica, record, key ? *key : "Player", attributes, firstPerson, slots);
                view.create(actor, outfit, record);
                Log(Debug::Verbose) << "Actor outfit " << id << " record=" << record
                                    << " parts=" << outfit.mParts.size() << " scale=" << actor.mScale.x << ","
                                    << actor.mScale.z;
            }
            if (portrait)
            {
                const auto placement = glm::translate(
                    camera, glm::dvec3(preview->mRight, preview->mForward, preview->mHeight * actor.mScale.z));
                view.mParent.mNodes[actor.mRoot].mLocal
                    = glm::scale(glm::rotate(placement, preview->mYaw + preview->mOrbit, glm::dvec3(0, 0, 1)), actor.mScale);
                view.pose(lua, actor, {}, dt, false, "Nothing", false);
                continue;
            }
            const bool running = id == local ? movement.mRun && !movement.mSneak : flag("Running");
            const bool blocking = id == local ? movement.mBlocking : flag("Blocking");
            if (firstPerson)
            {
                view.pose(lua, actor, {}, dt, running, stance, blocking, movement.mSneak, grounded,
                    verticalVelocity, water - feet.z);
                auto offset = view.mViewOffset * actor.mScale;
                offset.z -= (1 - actor.mRaise) * view.mLower;
                const auto scaled = glm::scale(camera, glm::dvec3(view.mViewScale));
                view.mParent.mNodes[actor.mRoot].mLocal = glm::scale(glm::translate(scaled, offset), actor.mScale);
                continue;
            }
            const auto& p = state.mPosition;
            const auto previous = actor.mMotion.mFeet;
            auto step = actor.mMotion.advance(id == local ? feet : glm::dvec3(p.mX, p.mY, p.mZ),
                id == local ? yaw : state.mRotation.mZ, state.mTravelSequence, dt,
                id == local ? std::max(double(dt), 1e-8) : snapshotInterval, view.mSnapDistance);
            const auto placement = glm::translate(glm::dmat4(1.), actor.mMotion.mFeet);
            view.mParent.mNodes[actor.mRoot].mLocal
                = glm::scale(glm::rotate(placement, -actor.mMotion.mYaw, glm::dvec3(0, 0, 1)), actor.mScale);
            const auto displacement = actor.mMotion.mFeet - previous;
            const double heading = actor.mMotion.mYaw;
            if (!step.mReset && step.mDistance > 0)
            {
                actor.mForward = displacement.y * std::cos(heading) + displacement.x * std::sin(heading);
                actor.mRight = displacement.x * std::cos(heading) - displacement.y * std::sin(heading);
            }
            // Keep placement frame-accurate even when a distant skeleton is sampled less often.
            actor.mElapsed += dt;
            actor.mDistance += step.mDistance;
            actor.mRotation += step.mTurn;
            if (!step.mReset && id != local && actor.mElapsed < view.mUpdateInterval
                && glm::distance(actor.mMotion.mFeet, feet) > view.mUpdateDistance)
                continue;
            step.mDistance = std::exchange(actor.mDistance, 0.);
            step.mTurn = std::exchange(actor.mRotation, 0.);
            const float elapsed = std::exchange(actor.mElapsed, 0.f);
            view.pose(lua, actor, step, elapsed, running, stance, blocking,
                id == local ? movement.mSneak : flag("Sneaking"), id == local ? grounded : state.mGrounded,
                id == local ? verticalVelocity : state.mInertia.mZ,
                water - actor.mMotion.mFeet.z);
        }
        std::erase_if(view.mActors, [&](const auto& entry) {
            if (visible.contains(entry.first))
                return false;
            release(entry.second);
            return true;
        });
    }
}
