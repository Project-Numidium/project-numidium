#include "scenemodel.hpp"

#include "imagemanager.hpp"
#include "scenecontrollers.hpp"

#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/nif/effect.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/materialrules.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/nif/texture.hpp>
#include <components/render/rig.hpp>
#include <components/vfs/manager.hpp>

#include <assimp/scene.h>
#include <sstream>

#include <glm/gtc/type_ptr.hpp>

namespace Resource
{
    VFS::Path::Normalized colladaTexture(
        std::string_view source, VFS::Path::NormalizedView model, const VFS::Manager& vfs)
    {
        VFS::Path::Normalized path(source);
        if (vfs.exists(path))
            return path;
        auto folder = model.parent();
        std::string_view relative = path.value();
        while (relative.starts_with("../") || relative.starts_with("./"))
        {
            if (relative.starts_with("../"))
                folder = folder.parent();
            relative.remove_prefix(relative.find('/') + 1);
        }
        const auto local = VFS::Path::join(folder, VFS::Path::Normalized(relative));
        if (vfs.exists(local))
            return local;
        return Misc::ResourceHelpers::correctTexturePath(path, vfs);
    }

    namespace
    {
        void finishMesh(Render::Mesh& mesh)
        {
            if (mesh.mPositions.empty())
                return;
            auto low = mesh.mPositions.front();
            auto high = low;
            for (const auto& point : mesh.mPositions)
            {
                low = glm::min(low, point);
                high = glm::max(high, point);
            }
            mesh.mBounds = { (low + high) * 0.5f, glm::length(high - low) * 0.5 };
        }

        void billboard(SceneModel& model, VFS::Path::NormalizedView path, ImageManager& images)
        {
            auto mesh = std::make_shared<Render::Mesh>();
            mesh->mPositions = { { -0.5f, 0, 0 }, { 0.5f, 0, 0 }, { -0.5f, 0, 1 }, { 0.5f, 0, 1 } };
            mesh->mUV = { { 0, 1 }, { 1, 1 }, { 0, 0 }, { 1, 0 } };
            mesh->mNormals.assign(4, { 0, -1, 0 });
            mesh->mOrigins.assign(4, { 0, 0, 0, 1 });
            mesh->mAxes.assign(4, { 0, 0, 1 });
            mesh->mIndices = { 0, 1, 2, 2, 1, 3 };
            finishMesh(*mesh);
            model.mBillboard = true;
            model.mScene.mRoots.push_back(0);
            model.mNames.emplace_back(path.stem());
            auto& node = model.mScene.mNodes.emplace_back();
            node.mMesh = std::move(mesh);
            node.mSurface = std::make_unique<Render::Surface>();
            node.mSurface->mTest = 6;
            node.mSurface->mCutoff = 128.f / 255.f;
            VFS::Path::Normalized image("textures/trees/billboards");
            image /= std::string(path.stem()) + ".dds";
            node.mSurface->mBase = images.getImage(image);
        }

        bool collada(
            SceneModel& model, const Asset::Collada& asset, VFS::Path::NormalizedView path, ImageManager& images)
        {
            const auto& scene = *asset.mScene;
            if (!scene.mRootNode)
                return false;
            for (unsigned i = 0; i < scene.mNumMeshes; ++i)
                if (scene.mMeshes[i]->mPrimitiveTypes != aiPrimitiveType_TRIANGLE)
                    return false;

            model.mCollada = true;
            for (unsigned i = 0; i < scene.mNumMeshes; ++i)
                model.mSkinned |= scene.mMeshes[i]->HasBones();
            const auto clips = readClips(asset);
            auto& nodes = model.mScene.mNodes;
            model.mScene.mRoots.push_back(0);
            std::vector<std::shared_ptr<const Render::Mesh>> meshes(scene.mNumMeshes);
            const auto add = [&](auto&& self, const aiNode& input) -> bool {
                const auto id = nodes.size();
                auto& transform = nodes.emplace_back();
                const std::string name = input.mName.C_Str();
                const auto& joint = model.mNames.emplace_back(
                    (scene.HasAnimations() || model.mSkinned) ? Misc::StringUtils::underscoresToSpaces(name) : name);
                if (Misc::StringUtils::ciEqual(name, "Collision"))
                    transform.mMask = 0;
                glm::dmat4 local;
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        local[i][j] = input.mTransformation[j][i];
                transform.mLocal = local;
                if (std::ranges::any_of(*clips, [&](const auto& clip) { return clip.mChannels.contains(joint); }))
                    model.mTracks.push_back({ id, AnimationTrack(clips, joint), true });
                const auto descriptions = asset.mDescriptions.find(name);
                if (descriptions != asset.mDescriptions.end())
                    model.mMetadata.emplace(id, descriptions->second);
                for (unsigned i = 0; i < input.mNumMeshes; ++i)
                {
                    const unsigned index = input.mMeshes[i];
                    const auto& source = *scene.mMeshes[index];
                    nodes[id].mChildren.push_back({ nodes.size() });
                    auto& shape = nodes.emplace_back();
                    model.mNames.emplace_back(source.mName.C_Str());
                    if (!meshes[index])
                    {
                        auto mesh = std::make_shared<Render::Mesh>();
                        for (unsigned j = 0; j < source.mNumVertices; ++j)
                        {
                            const auto& p = source.mVertices[j];
                            mesh->mPositions.emplace_back(p.x, p.y, p.z);
                            if (source.HasNormals())
                            {
                                const auto& n = source.mNormals[j];
                                mesh->mNormals.emplace_back(n.x, n.y, n.z);
                            }
                            if (source.HasVertexColors(0))
                            {
                                const auto& c = source.mColors[0][j];
                                mesh->mColors.emplace_back(c.r, c.g, c.b, c.a);
                            }
                            if (source.HasTextureCoords(0))
                            {
                                const auto& uv = source.mTextureCoords[0][j];
                                mesh->mUV.emplace_back(uv.x, 1.f - uv.y);
                            }
                        }
                        for (unsigned j = 0; j < source.mNumFaces; ++j)
                        {
                            const auto& face = source.mFaces[j];
                            if (face.mNumIndices != 3)
                                return false;
                            mesh->mIndices.insert(mesh->mIndices.end(), face.mIndices, face.mIndices + 3);
                        }
                        if (source.HasBones())
                        {
                            auto& skin = mesh->mSkin.emplace();
                            std::vector<Render::Skin::Weights> weights(source.mNumVertices);
                            for (unsigned b = 0; b < source.mNumBones; ++b)
                            {
                                const auto& bone = *source.mBones[b];
                                auto& target = skin.mBones.emplace_back();
                                target.mName = Misc::StringUtils::underscoresToSpaces(bone.mName.C_Str());
                                for (int col = 0; col < 4; ++col)
                                    for (int row = 0; row < 4; ++row)
                                        target.mInvBindMatrix[col][row] = bone.mOffsetMatrix[row][col];
                                for (unsigned w = 0; w < bone.mNumWeights; ++w)
                                {
                                    const auto& weight = bone.mWeights[w];
                                    weights.at(weight.mVertexId).emplace_back(b, weight.mWeight);
                                }
                            }
                            skin.setInfluences(weights);
                        }
                        finishMesh(*mesh);
                        meshes[index] = std::move(mesh);
                    }
                    shape.mMesh = meshes[index];
                    auto& surface = *(shape.mSurface = std::make_unique<Render::Surface>());
                    const auto& material = *scene.mMaterials[source.mMaterialIndex];
                    if (descriptions != asset.mDescriptions.end())
                    {
                        constexpr std::array<std::string_view, 8> modes{ "ALWAYS", "LESS", "EQUAL", "LEQUAL", "GREATER",
                            "NOTEQUAL", "GEQUAL", "NEVER" };
                        for (const auto& text : descriptions->second)
                        {
                            std::istringstream data(text);
                            std::string tag, mode, required;
                            float cutoff;
                            if (!(data >> tag >> mode >> cutoff >> required) || tag != "alphatest"
                                || required != material.GetName().C_Str())
                                continue;
                            auto test = std::ranges::find(modes, mode);
                            if (test != modes.end())
                            {
                                surface.mTest = static_cast<unsigned>(test - modes.begin());
                                surface.mCutoff = cutoff;
                            }
                        }
                    }
                    auto& colors = surface.mColors.emplace();
                    const auto color = [&](const char* key, unsigned type, unsigned slot, glm::vec4& out) {
                        aiColor4D c;
                        if (material.Get(key, type, slot, c) == AI_SUCCESS)
                            out = { c.r, c.g, c.b, c.a };
                    };
                    color(AI_MATKEY_COLOR_DIFFUSE, colors.mDiffuse);
                    color(AI_MATKEY_COLOR_AMBIENT, colors.mAmbient);
                    color(AI_MATKEY_COLOR_EMISSIVE, colors.mEmission);
                    color(AI_MATKEY_COLOR_SPECULAR, colors.mSpecular);
                    float opacity = 1;
                    material.Get(AI_MATKEY_OPACITY, opacity);
                    colors.mDiffuse.a *= opacity;
                    surface.mBlend = colors.mDiffuse.a < 1 || material.GetTextureCount(aiTextureType_OPACITY);
                    auto texture = [&](aiTextureType type, Render::TexturePtr& out) {
                        aiString file;
                        if (material.GetTexture(type, 0, &file) == AI_SUCCESS)
                            out = images.getImage(colladaTexture(file.C_Str(), path, *images.getVFS()));
                    };
                    texture(aiTextureType_DIFFUSE, surface.mBase);
                    texture(aiTextureType_NORMALS, surface.mNormal);
                    texture(aiTextureType_EMISSIVE, surface.mGlow);
                }
                for (unsigned i = 0; i < input.mNumChildren; ++i)
                {
                    nodes[id].mChildren.push_back({ nodes.size() });
                    if (!self(self, *input.mChildren[i]))
                        return false;
                }
                return true;
            };
            return add(add, *scene.mRootNode);
        }

        // A NIF can instance the same record below several parents. A pose is local to
        // an occurrence, whereas the first occurrence retains the collision record ID.
        bool expandInstances(Render::Hierarchy& scene)
        {
            std::vector<size_t> parents(scene.mNodes.size(), Render::NoParent);
            for (size_t i = 0; i < scene.mNodes.size(); ++i)
            {
                for (size_t j = 0; j < scene.mNodes[i].mChildren.size(); ++j)
                {
                    const auto child = scene.mNodes[i].mChildren[j].mIndex;
                    if (child <= i || parents.at(child) != Render::NoParent)
                    {
                        const auto& source = scene.mNodes[child];
                        for (size_t parent = i; parent != Render::NoParent; parent = parents[parent])
                            if (scene.mNodes[parent].mId == source.mId)
                                return false;
                        if (scene.mNodes.size() >= 1'000'000)
                            return false;
                        Render::SceneNode copy;
                        copy.mId = source.mId;
                        copy.mChildren = source.mChildren;
                        copy.mLocal = source.mLocal;
                        copy.mMask = source.mMask;
                        scene.mNodes[i].mChildren[j].mIndex = scene.mNodes.size();
                        scene.mNodes.push_back(std::move(copy));
                        parents.push_back(i);
                    }
                    else
                        parents[child] = i;
                }
            }
            return true;
        }

        bool nif(SceneModel& model, const Nif::NIFFile& file, ImageManager& images)
        {
            bool markers = false;
            size_t firstTexture = Render::NoParent;
            for (const auto& record : file.mRecords)
            {
                const auto* object = dynamic_cast<const Nif::NiAVObject*>(record.get());
                if (!object)
                    continue;
                switch (object->mRecordType)
                {
                    case Nif::RC_NiNode:
                    case Nif::RC_NiBSParticleNode:
                    case Nif::RC_NiParticleSystem:
                    case Nif::RC_NiParticles:
                    case Nif::RC_NiBillboardNode:
                    case Nif::RC_NiTextureEffect:
                    case Nif::RC_NiLight:
                    case Nif::RC_AvoidNode:
                    case Nif::RC_NiCamera: // A named transform in a first-person rig.
                    case Nif::RC_NiBSAnimationNode:
                    case Nif::RC_RootCollisionNode:
                    case Nif::RC_NiSwitchNode:
                        break;
                    case Nif::RC_NiTriShape:
                    case Nif::RC_NiTriStrips:
                        if (const auto& skin = static_cast<const Nif::NiGeometry*>(object)->mSkin; !skin.empty())
                        {
                            if (skin->mRecordType != Nif::RC_NiSkinInstance)
                                return false;
                            model.mSkinned = true;
                        }
                        break;
                    default:
                        return false;
                }
                for (const auto& extra : object->getExtraList())
                {
                    if (extra.empty())
                        continue;
                    if (extra->mRecordType == Nif::RC_NiTextKeyExtraData)
                        Nif::extractTextKeys(
                            static_cast<const Nif::NiTextKeyExtraData*>(extra.getPtr()), model.mTextKeys);
                    if (extra->mRecordType == Nif::RC_NiStringExtraData)
                    {
                        const auto& value = static_cast<const Nif::NiStringExtraData*>(extra.getPtr())->mData;
                        markers |= value == "MRK" && object->mParents.empty();
                    }
                    if (extra->mRecordType == Nif::RC_BSXFlags
                        && (static_cast<const Nif::NiIntegerExtraData*>(extra.getPtr())->mData & 32))
                        markers |= object->mParents.empty();
                }
            }
            model.mScene = Nif::describeHierarchy(file);
            if (!expandInstances(model.mScene))
                return false;
            auto& nodes = model.mScene.mNodes;
            std::vector<bool> autoplay(nodes.size(), Nif::autoPlay(file));
            std::vector<unsigned> uv(nodes.size());
            std::vector<const Nif::NiMaterialProperty*> colorSources(nodes.size());
            std::vector<Render::Surface::Colors> materials(nodes.size());
            std::vector<bool> specular(nodes.size(), true), emissiveOnly(nodes.size());
            const bool variants = Nif::usesVariantNormals(file.mVersion);
            std::vector<bool> mapped(nodes.size());
            const bool legacy = file.mVersion <= Nif::NIFFile::VER_MW;
            for (auto& colors : materials)
                colors.mVertexMode = 2;
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                auto& node = nodes[i];
                const auto& object = static_cast<const Nif::NiAVObject&>(*file.mRecords[node.mId - 1]);
                model.mNames.push_back(object.mName);
                for (const auto& extra : object.getExtraList())
                {
                    if (extra.empty() || extra->mRecordType != Nif::RC_NiStringExtraData)
                        continue;
                    const auto& value = static_cast<const Nif::NiStringExtraData*>(extra.getPtr())->mData;
                    if (value == "BONE")
                        model.mCustomBones.push_back(i);
                    if (value.starts_with("numidium:data"))
                        model.mMetadata[i].push_back(value);
                }
                if (object.mRecordType == Nif::RC_NiSwitchNode)
                    model.mSwitches.push_back(i);
                if (Misc::StringUtils::ciEqual(object.mName, "Bounding Box")
                    || (legacy
                        && (Misc::StringUtils::ciStartsWith(object.mName, "shadow")
                            || Misc::StringUtils::ciStartsWith(object.mName, "tri shadow"))))
                    node.mMask = 0;
                if (markers
                    && (legacy ? Misc::StringUtils::ciStartsWith(object.mName, "tri editormarker")
                               : (Misc::StringUtils::ciStartsWith(object.mName, "EditorMarker")
                                   || Misc::StringUtils::ciStartsWith(object.mName, "VisibilityEditorMarker"))))
                    node.mMask = 0;
                if (object.mRecordType == Nif::RC_NiBSAnimationNode || object.mRecordType == Nif::RC_NiBSParticleNode)
                    autoplay[i] = autoplay[i] || (object.mFlags & Nif::NiNode::AnimFlag_AutoPlay) != 0;
                auto& colors = materials[i];
                if (!object.mProperties.empty())
                {
                    auto& surface = *(node.mSurface = std::make_unique<Render::Surface>());
                    for (const auto& property : object.mProperties)
                    {
                        if (property.empty())
                            continue;
                        if (const auto* material = dynamic_cast<const Nif::NiMaterialProperty*>(property.getPtr()))
                        {
                            colorSources[i] = material;
                            const auto data = Nif::describeMaterial(*material);
                            colors.mDiffuse = glm::make_vec4(data.mDiffuse.data());
                            colors.mAmbient = glm::make_vec4(data.mAmbient.data());
                            colors.mEmission = glm::make_vec4(data.mEmissive.data());
                            colors.mEmission.w = data.mEmissiveMultiplier;
                            colors.mSpecular = glm::make_vec4(data.mSpecular.data());
                            colors.mSpecular.w = data.mShininess;
                        }
                        else if (const auto* vertex
                            = dynamic_cast<const Nif::NiVertexColorProperty*>(property.getPtr()))
                        {
                            colors.mVertexMode = static_cast<unsigned>(vertex->mVertexMode);
                            emissiveOnly[i]
                                = vertex->mLightingMode == Nif::NiVertexColorProperty::LightMode::LightMode_Emissive;
                        }
                        else if (const auto* spec = dynamic_cast<const Nif::NiSpecularProperty*>(property.getPtr()))
                        {
                            specular[i] = spec->mEnable;
                        }
                        else if (const auto* alpha = dynamic_cast<const Nif::NiAlphaProperty*>(property.getPtr()))
                        {
                            surface.mBlend = alpha->useAlphaBlending();
                            surface.mAdditive = alpha->destinationBlendMode() == 0;
                            if (alpha->useAlphaTesting())
                            {
                                surface.mTest = alpha->alphaTestMode();
                                surface.mCutoff = alpha->mThreshold / 255.f;
                            }
                        }
                        else if (const auto* textures
                            = dynamic_cast<const Nif::NiTexturingProperty*>(property.getPtr()))
                        {
                            if (firstTexture == Render::NoParent && object.mParents.empty())
                                firstTexture = textures->mRecordIndex;
                            else if (textures->mRecordIndex == firstTexture)
                                model.mEffectTextures.push_back(i);
                            if (!addControllers(model, i, *textures, autoplay[i], images))
                                return false;
                            const auto load = [&](size_t stage, Render::TexturePtr& out) {
                                const auto texture = Nif::describeTexture(*textures, stage);
                                if (!texture)
                                    return;
                                if (stage == Nif::NiTexturingProperty::BaseTexture)
                                    uv[i] = texture->mUVSet;
                                if (const auto* name = std::get_if<std::string_view>(&texture->mSource))
                                {
                                    const auto fixed = Misc::ResourceHelpers::correctTexturePath(
                                        VFS::Path::Normalized(*name), *images.getVFS());
                                    out = images.getImage(fixed);
                                    if (variants && stage == Nif::NiTexturingProperty::BaseTexture)
                                    {
                                        const auto map = Nif::variantNormal(fixed);
                                        mapped[i] = map != fixed && images.getVFS()->exists(map);
                                        if (mapped[i])
                                            surface.mNormal = images.getImage(map);
                                    }
                                }
                                else if (const auto* image = std::get_if<Render::ImageView>(&texture->mSource))
                                    out = Render::embeddedTexture(*image);
                            };
                            load(Nif::NiTexturingProperty::BaseTexture, surface.mBase);
                            load(Nif::NiTexturingProperty::GlowTexture, surface.mGlow);
                        }
                    }
                }
                if (object.mRecordType == Nif::RC_NiBillboardNode)
                {
                    using Mode = Nif::NiBillboardNode::BillboardMode;
                    const auto mode = static_cast<const Nif::NiBillboardNode&>(object).mMode;
                    if (!node.mSurface)
                        node.mSurface = std::make_unique<Render::Surface>();
                    node.mSurface->mFacing = (mode == Mode::RotateAboutUp || mode == Mode::BSRotateAboutUp) ? 2 : 1;
                }
                if (const auto* group = dynamic_cast<const Nif::NiNode*>(&object))
                    for (const auto& effect : group->mEffects)
                    {
                        if (effect.empty() || effect->mRecordType != Nif::RC_NiTextureEffect)
                            continue;
                        const auto& env = static_cast<const Nif::NiTextureEffect&>(effect.get());
                        if (!env.mSwitchState || env.mTexture.empty() || env.mTexture->mFile.empty()
                            || env.mTextureType != Nif::NiTextureEffect::TextureType::EnvironmentMap
                            || env.mCoordGenType != Nif::NiTextureEffect::CoordGenType::SphereMap)
                            continue;
                        if (!node.mSurface)
                            node.mSurface = std::make_unique<Render::Surface>();
                        node.mSurface->mEnvironment = images.getImage(Misc::ResourceHelpers::correctTexturePath(
                            VFS::Path::Normalized(env.mTexture->mFile), *images.getVFS()));
                    }
                if (!addControllers(model, i, object, autoplay[i], images))
                    return false;
                for (const auto& edge : node.mChildren)
                {
                    autoplay[edge.mIndex] = autoplay[i];
                    uv[edge.mIndex] = uv[i];
                    colorSources[edge.mIndex] = colorSources[i];
                    materials[edge.mIndex] = colors;
                    mapped[edge.mIndex] = mapped[i];
                    specular[edge.mIndex] = specular[i];
                    emissiveOnly[edge.mIndex] = emissiveOnly[i];
                }
                if (const auto* geometry = dynamic_cast<const Nif::NiGeometry*>(&object))
                {
                    if (!node.mSurface)
                        node.mSurface = std::make_unique<Render::Surface>();
                    if (mapped[i])
                        colors.mVertexMode = 2;
                    else if (emissiveOnly[i] && colors.mVertexMode == 2)
                        colors.mVertexMode = 0;
                    Nif::applyMaterialRules(
                        colors.mDiffuse, colors.mAmbient, colors.mSpecular, variants, mapped[i], emissiveOnly[i]);
                    if (legacy || !specular[i])
                        colors.mSpecular = {};
                    node.mSurface->mColors = colors;
                    if (colorSources[i]
                        && !addControllers(model, i, *colorSources[i], autoplay[i], images, emissiveOnly[i], mapped[i]))
                        return false;
                    if (dynamic_cast<const Nif::NiParticles*>(geometry))
                        continue;
                    auto mesh = Render::makeActorMesh(Nif::describeMesh(*geometry), uv[i]);
                    if (!geometry->mSkin.empty())
                        mesh->mSkin = Nif::describeSkin(*geometry->mSkin.getPtr(), mesh->mPositions.size());
                    for (auto link = object.mController; !link.empty(); link = link->mNext)
                    {
                        if (!link->isActive() || link->mRecordType != Nif::RC_NiGeomMorpherController)
                            continue;
                        const auto* ctrl = static_cast<const Nif::NiGeomMorpherController*>(link.getPtr());
                        if (ctrl->mData.empty() || ctrl->mData->mMorphs.empty())
                            return false;
                        SceneModel::Morph track{ i, Nif::ControllerTime(ctrl), autoplay[i], {}, ctrl->mWeights, {} };
                        for (const auto& morph : ctrl->mData->mMorphs)
                        {
                            if (morph.mVertices.size() != mesh->mPositions.size())
                                return false;
                            auto& points = mesh->mMorphs.emplace_back();
                            points.reserve(morph.mVertices.size());
                            for (const auto& point : morph.mVertices)
                                points.push_back(Misc::Convert::toGlm(point));
                            if (ctrl->mInterpolators.empty())
                                track.mKeys.emplace_back(morph.mKeyFrames);
                        }
                        for (const auto& interpolator : ctrl->mInterpolators)
                        {
                            if (interpolator.empty())
                                track.mKeys.emplace_back();
                            else if (interpolator->mRecordType == Nif::RC_NiBlendFloatInterpolator)
                            {
                                const float value
                                    = static_cast<const Nif::NiBlendFloatInterpolator*>(interpolator.getPtr())->mValue;
                                track.mKeys.emplace_back(nullptr, value >= 0.f && value <= 1.f ? value : 0.f);
                            }
                            else if (interpolator->mRecordType == Nif::RC_NiFloatInterpolator)
                                track.mKeys.emplace_back(
                                    static_cast<const Nif::NiFloatInterpolator*>(interpolator.getPtr()));
                            else
                                return false;
                        }
                        track.mWeights.resize(track.mKeys.size());
                        model.mMorphs.push_back(std::move(track));
                    }
                    finishMesh(*mesh);
                    node.mMesh = std::move(mesh);
                }
            }
            return true;
        }
    }

    void SceneModel::Morph::sample(Render::SceneNode& node, float time)
    {
        const float input = mClock.calculate(time);
        bool changed = node.mDeformation->mPositions.empty();
        for (size_t i = 1; i < mKeys.size(); ++i)
        {
            const float weight
                = mKeys[i].empty() ? 0.f : mKeys[i].interpKey(input) * (i < mFactors.size() ? mFactors[i] : 1.f);
            changed |= weight != mWeights[i];
            mWeights[i] = weight;
        }
        if (changed)
            node.mDeformation->morph(*node.mMesh, mWeights);
    }

    void SceneModel::configureEffect(Render::TexturePtr texture, bool firstOnly, bool ambient)
    {
        for (size_t i = 0; i < mScene.mNodes.size(); ++i)
        {
            auto& surface = mScene.mNodes[i].mSurface;
            if (!surface)
                continue;
            if (texture
                && (firstOnly ? std::ranges::find(mEffectTextures, i) != mEffectTextures.end() : bool(surface->mBase)))
                surface->mBase = texture;
            if (ambient && surface->mColors)
                surface->mColors->mEmission = glm::vec4(1.f);
        }
    }

    bool SceneModel::hasNode(std::string_view name) const
    {
        return std::ranges::any_of(mNames, [&](const auto& value) { return Misc::StringUtils::ciEqual(value, name); });
    }

    bool SceneModel::appendBones(const SceneModel& source)
    {
        // Bring in only marked branches. Record IDs belong to the source file, not the actor.
        if (source.mCustomBones.empty())
            return true;
        const auto& nodes = source.mScene.mNodes;
        auto copy = source.instantiate();
        std::vector<size_t> remap(nodes.size(), Render::NoParent);
        std::vector<bool> marked(nodes.size());
        for (const auto i : source.mCustomBones)
            marked.at(i) = true;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            for (const auto edge : nodes[i].mChildren)
            {
                const auto child = edge.mIndex;
                size_t parent = remap[i];
                if (parent == Render::NoParent)
                {
                    if (!marked[child])
                        continue;
                    auto found = std::ranges::find_if(
                        mNames, [&](const auto& name) { return Misc::StringUtils::ciEqual(name, source.mNames[i]); });
                    if (found == mNames.end())
                        continue;
                    parent = found - mNames.begin();
                }
                remap[child] = mScene.mNodes.size();
                mScene.mNodes[parent].mChildren.push_back({ remap[child], edge.mEnabled });
                auto& target = mScene.mNodes.emplace_back(std::move(copy->mScene.mNodes[child]));
                target.mChildren.clear();
                target.mId = 0;
                if (target.mMesh)
                {
                    mHasGeometry = true;
                    mSkinned |= target.mMesh->mSkin.has_value();
                }
                mNames.push_back(source.mNames[child]);
            }
        }
        for (size_t index : source.mSwitches)
            if (remap[index] != Render::NoParent)
                mSwitches.push_back(remap[index]);
        for (const auto& track : source.mControllers)
            if (remap[track.mIndex] != Render::NoParent)
            {
                auto& controller = mControllers.emplace_back(track);
                controller.mIndex = remap[track.mIndex];
                if (track.mTarget != Render::NoParent)
                    controller.mTarget = remap[track.mTarget];
            }
        for (const auto& track : source.mMorphs)
            if (remap[track.mIndex] != Render::NoParent)
                mMorphs.emplace_back(track).mIndex = remap[track.mIndex];
        for (const auto& track : source.mTracks)
            if (remap[track.mIndex] != Render::NoParent)
                mTracks.emplace_back(track).mIndex = remap[track.mIndex];
        return true;
    }

    bool SceneModel::hasSwitch(std::string_view name) const
    {
        return std::ranges::any_of(mSwitches, [&](size_t index) { return mNames[index] == name; });
    }

    bool SceneModel::select(std::string_view name, unsigned child)
    {
        bool changed = false;
        for (const auto index : mSwitches)
        {
            if (mNames[index] != name)
                continue;
            auto& children = mScene.mNodes[index].mChildren;
            const auto selected = child < children.size() ? child : 0;
            for (size_t i = 0; i < children.size(); ++i)
            {
                changed |= children[i].mEnabled != (i == selected);
                children[i].mEnabled = i == selected;
            }
        }
        return changed;
    }

    void SceneModel::updateBounds()
    {
        bool valid = false;
        mScene.traverse([&](size_t index, Render::ScenePath, const glm::dmat4& world) {
            const auto& mesh = mScene.mNodes[index].mMesh;
            if (const auto& sprites = mScene.mNodes[index].mParticles)
                for (const auto& particle : *sprites)
                {
                    const auto& v = particle.mPositionSize;
                    const glm::dvec3 center(world * glm::dvec4(v[0], v[1], v[2], 1.));
                    const double radius = std::abs(v[3]) * glm::length(glm::dvec3(world[0]));
                    mMin = valid ? glm::min(mMin, center - radius) : center - radius;
                    mMax = valid ? glm::max(mMax, center + radius) : center + radius;
                    valid = true;
                }
            if (!mesh || mesh->mBounds.mRadius < 0.)
                return;
            const auto& streams = mScene.mNodes[index].mDeformation;
            const auto include = [&](const glm::vec3& point) {
                const glm::dvec3 p(world * glm::dvec4(point, 1.));
                mMin = valid ? glm::min(mMin, p) : p;
                mMax = valid ? glm::max(mMax, p) : p;
                valid = true;
            };
            if (streams && mesh->mSkin && !mesh->mSkin->mInfluences.empty())
            {
                mesh->mSkin->deform(streams->mPose, [&](size_t vertex, const glm::mat4& pose) {
                    include(glm::vec3(pose
                        * glm::vec4(
                            streams->mPositions.empty() ? mesh->mPositions.at(vertex) : streams->mPositions.at(vertex),
                            1.f)));
                });
                return;
            }
            if (!mDynamicBounds || streams)
            {
                const auto& positions
                    = streams && !streams->mPositions.empty() ? streams->mPositions : mesh->mPositions;
                for (const auto& point : positions)
                    include(point);
                return;
            }
            const glm::dvec3 center(world * glm::dvec4(mesh->mBounds.mCenter, 1.));
            const glm::dmat3 axes = glm::transpose(glm::dmat3(world));
            glm::dvec3 extent;
            for (int axis = 0; axis < 3; ++axis)
                extent[axis] = glm::length(axes[axis]) * mesh->mBounds.mRadius;
            mMin = valid ? glm::min(mMin, center - extent) : center - extent;
            mMax = valid ? glm::max(mMax, center + extent) : center + extent;
            valid = true;
        });
        if (!valid)
            mMin = mMax = {};
    }

    std::shared_ptr<SceneModel> SceneModel::instantiate(std::optional<std::string_view> filter, bool skeletonOnly) const
    {
        const auto& nodes = mScene.mNodes;
        auto roots = mScene.mRoots;
        std::vector<bool> keep(nodes.size(), !filter);
        if (filter)
        {
            std::vector<Render::Part> parts(nodes.size());
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                const auto& node = nodes[i];
                parts[i].mName = mNames[i];
                parts[i].mSkinned = node.mMask && node.mMesh && node.mMesh->mSkin.has_value();
                for (auto edge : node.mChildren)
                    parts[edge.mIndex].mParent = i;
            }
            for (auto root : roots)
                parts[root].mParent = Render::NoParent;
            if (mCollada)
            {
                // Collada supplies a separate source skeleton. Keep only the weighted shapes.
                roots.clear();
                for (size_t i = 0; i < parts.size(); ++i)
                    if (parts[i].mSkinned)
                        roots.push_back(i);
            }
            else
                roots = Render::selectParts(parts, *filter, "tri ");
            if (roots.empty())
                return {};
            for (auto root : roots)
                keep[root] = true;
            for (size_t i = 0; i < nodes.size(); ++i)
                if (keep[i])
                    for (auto edge : nodes[i].mChildren)
                        keep[edge.mIndex] = true;
        }
        auto instance = std::make_shared<SceneModel>();
        instance->mDuration = mDuration;
        instance->mDynamicBounds = true;
        instance->mTextKeys = mTextKeys;
        instance->mCollada = mCollada;
        instance->mBillboard = mBillboard;
        instance->mMin = mMin;
        instance->mMax = mMax;
        instance->mScene.mMask = mScene.mMask;
        std::vector<size_t> remap(nodes.size(), Render::NoParent);
        size_t count = 0;
        for (size_t i = 0; i < nodes.size(); ++i)
            if (keep[i])
                remap[i] = count++;
        for (auto root : roots)
            instance->mScene.mRoots.push_back(remap[root]);
        instance->mNames.reserve(count);
        instance->mScene.mNodes.reserve(count);
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            if (!keep[i])
                continue;
            const auto& source = nodes[i];
            instance->mNames.push_back(mNames[i]);
            auto& node = instance->mScene.mNodes.emplace_back();
            node.mId = source.mId;
            node.mMask = source.mMask;
            for (auto edge : source.mChildren)
                node.mChildren.push_back({ remap[edge.mIndex], edge.mEnabled });
            node.mLocal = source.mLocal;
            node.mAbsolute = source.mAbsolute;
            if (skeletonOnly)
                continue;
            if (source.mParticles)
            {
                node.mParticles = std::make_unique<std::vector<Render::Particle>>();
                instance->mHasGeometry = true;
            }
            node.mMesh = source.mMesh;
            if (source.mSurface)
                node.mSurface = std::make_unique<Render::Surface>(*source.mSurface);
            if (node.mMesh)
            {
                instance->mHasGeometry = true;
                if (node.mMesh->mSkin || !node.mMesh->mMorphs.empty())
                    node.mDeformation = std::make_unique<Render::Deformation>();
                if (node.mMesh->mSkin)
                {
                    instance->mSkinned = true;
                    node.mDeformation->mPose.resize(node.mMesh->mSkin->mBones.size(), glm::mat4(1.f));
                }
            }
        }
        for (const auto& track : mTracks)
            if (keep[track.mIndex])
                instance->mTracks.emplace_back(track).mIndex = remap[track.mIndex];
        if (!skeletonOnly)
            for (const auto& track : mMorphs)
                if (keep[track.mIndex])
                    instance->mMorphs.emplace_back(track).mIndex = remap[track.mIndex];
        for (const auto& [index, values] : mMetadata)
            if (keep[index])
                instance->mMetadata.emplace(remap[index], values);
        for (const auto index : mEffectTextures)
            if (keep[index])
                instance->mEffectTextures.push_back(remap[index]);
        for (const auto& track : mControllers)
        {
            if (!keep[track.mIndex]
                || (skeletonOnly
                    && (nodes[track.mIndex].mMesh || nodes[track.mIndex].mParticles || nodes[track.mIndex].mSurface)))
                continue;
            auto& copy = instance->mControllers.emplace_back(track);
            copy.mIndex = remap[track.mIndex];
            if (copy.mTarget != Render::NoParent)
                copy.mTarget = remap.at(copy.mTarget);
        }
        for (auto index : mSwitches)
            if (keep[index])
                instance->mSwitches.push_back(remap[index]);
        return instance;
    }

    std::shared_ptr<const SceneModel> buildSceneModel(
        const Model& model, VFS::Path::NormalizedView path, ImageManager& images)
    {
        auto result = std::make_shared<SceneModel>();
        if (const auto* file = std::get_if<Nif::NIFFilePtr>(&model))
        {
            if (!nif(*result, **file, images))
                return {};
        }
        else if (const auto* asset = std::get_if<Asset::Collada>(&model))
        {
            if (!collada(*result, *asset, path, images))
                return {};
        }
        else
            billboard(*result, path, images);
        if (result->mScene.mNodes.empty())
            return {};
        result->mHasGeometry = std::ranges::any_of(result->mScene.mNodes,
            [](const auto& node) { return node.mParticles || (node.mMesh && !node.mMesh->mIndices.empty()); });
        result->updateBounds();
        return result;
    }
}
