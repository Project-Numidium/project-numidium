#include "scenemodel.hpp"

#include "imagemanager.hpp"

#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/vfs/manager.hpp>

#include <assimp/scene.h>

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
                if (scene.mMeshes[i]->HasBones() || scene.mMeshes[i]->mPrimitiveTypes != aiPrimitiveType_TRIANGLE)
                    return false;

            const auto clips = readClips(asset);
            auto& nodes = model.mScene.mNodes;
            model.mScene.mRoots.push_back(0);
            std::vector<std::shared_ptr<const Render::Mesh>> meshes(scene.mNumMeshes);
            const auto add = [&](auto&& self, const aiNode& input) -> bool {
                const auto id = nodes.size();
                auto& transform = nodes.emplace_back();
                const std::string name = input.mName.C_Str();
                const auto& joint = model.mNames.emplace_back(
                    scene.HasAnimations() ? Misc::StringUtils::underscoresToSpaces(name) : name);
                if (Misc::StringUtils::ciEqual(name, "Collision"))
                    transform.mMask = 0;
                glm::dmat4 local;
                for (int i = 0; i < 4; ++i)
                    for (int j = 0; j < 4; ++j)
                        local[i][j] = input.mTransformation[j][i];
                transform.mLocal = local;
                if (std::ranges::any_of(*clips, [&](const auto& clip) { return clip.mChannels.contains(joint); }))
                    model.mTracks.push_back({ id, AnimationTrack(clips, joint), true });
                if (const auto it = asset.mDescriptions.find(name);
                    it != asset.mDescriptions.end() && !it->second.empty())
                    return false;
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
                        finishMesh(*mesh);
                        meshes[index] = std::move(mesh);
                    }
                    shape.mMesh = meshes[index];
                    auto& surface = *(shape.mSurface = std::make_unique<Render::Surface>());
                    const auto& material = *scene.mMaterials[source.mMaterialIndex];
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

        bool nif(SceneModel& model, const Nif::NIFFile& file, ImageManager& images)
        {
            // Reject a whole incompatible model before decoding any textures. Never emit a partial model.
            for (const auto& record : file.mRecords)
            {
                const auto* object = dynamic_cast<const Nif::NiObjectNET*>(record.get());
                if (!object)
                    continue;
                if (!dynamic_cast<const Nif::NiAVObject*>(object))
                {
                    if (!object->mController.empty())
                        return false;
                    continue;
                }
                switch (object->mRecordType)
                {
                    case Nif::RC_NiNode:
                    case Nif::RC_NiBSAnimationNode:
                    case Nif::RC_RootCollisionNode:
                    case Nif::RC_NiSwitchNode:
                        break;
                    case Nif::RC_NiTriShape:
                    case Nif::RC_NiTriStrips:
                        if (!static_cast<const Nif::NiGeometry*>(object)->mSkin.empty())
                            return false;
                        break;
                    default:
                        return false;
                }
                for (const auto& extra : object->getExtraList())
                {
                    if (extra.empty())
                        continue;
                    if (extra->mRecordType == Nif::RC_NiStringExtraData)
                    {
                        const auto& value = static_cast<const Nif::NiStringExtraData*>(extra.getPtr())->mData;
                        if (value == "MRK" || value == "BONE" || value.starts_with("numidium:data"))
                            return false;
                    }
                    if (extra->mRecordType == Nif::RC_BSXFlags
                        && (static_cast<const Nif::NiIntegerExtraData*>(extra.getPtr())->mData & 32))
                        return false;
                }
                if (!object->mController.empty())
                {
                    const auto& ctrl = object->mController;
                    if (!ctrl->mNext.empty() || ctrl->mRecordType != Nif::RC_NiKeyframeController)
                        return false;
                    const auto& key = static_cast<const Nif::NiKeyframeController&>(ctrl.get());
                    if (!key.mInterpolator.empty() && key.mInterpolator->mRecordType != Nif::RC_NiTransformInterpolator)
                        return false;
                }
            }
            model.mScene = Nif::describeHierarchy(file);
            auto& nodes = model.mScene.mNodes;
            std::vector<bool> autoplay(nodes.size()), hasParent(nodes.size());
            std::vector<unsigned> uv(nodes.size());
            std::vector<Render::Surface::Colors> materials(nodes.size());
            std::vector<bool> specular(nodes.size(), true), emissiveOnly(nodes.size());
            const bool legacy = file.mVersion <= Nif::NIFFile::VER_MW;
            for (auto& colors : materials)
                colors.mVertexMode = 2;
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                auto& node = nodes[i];
                const auto& object = static_cast<const Nif::NiAVObject&>(*file.mRecords[node.mId - 1]);
                model.mNames.push_back(object.mName);
                if (object.mRecordType == Nif::RC_NiSwitchNode)
                    model.mSwitches.push_back(i);
                if (Misc::StringUtils::ciEqual(object.mName, "Bounding Box")
                    || (legacy
                        && (Misc::StringUtils::ciStartsWith(object.mName, "shadow")
                            || Misc::StringUtils::ciStartsWith(object.mName, "tri shadow"))))
                    node.mMask = 0;
                if (object.mRecordType == Nif::RC_NiBSAnimationNode)
                    autoplay[i] = (object.mFlags & Nif::NiNode::AnimFlag_AutoPlay) != 0;
                if (!object.mController.empty() && object.mController->isActive())
                {
                    const auto* key = static_cast<const Nif::NiKeyframeController*>(object.mController.getPtr());
                    model.mTracks.push_back({ i, AnimationTrack(key), autoplay[i] });
                }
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
                                = vertex->mVertexMode == Nif::NiVertexColorProperty::VertexMode::VertMode_SrcAmbDif
                                && vertex->mLightingMode == Nif::NiVertexColorProperty::LightMode::LightMode_Emissive;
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
                            const auto load = [&](size_t stage, Render::TexturePtr& out) {
                                const auto texture = Nif::describeTexture(*textures, stage);
                                if (!texture)
                                    return;
                                if (stage == Nif::NiTexturingProperty::BaseTexture)
                                    uv[i] = texture->mUVSet;
                                if (const auto* name = std::get_if<std::string_view>(&texture->mSource))
                                    out = images.getImage(Misc::ResourceHelpers::correctTexturePath(
                                        VFS::Path::Normalized(*name), *images.getVFS()));
                                else if (const auto* image = std::get_if<Render::ImageView>(&texture->mSource))
                                    out = Render::embeddedTexture(*image);
                            };
                            load(Nif::NiTexturingProperty::BaseTexture, surface.mBase);
                            load(Nif::NiTexturingProperty::GlowTexture, surface.mGlow);
                        }
                    }
                }
                for (const auto& edge : node.mChildren)
                {
                    if (edge.mIndex <= i || hasParent.at(edge.mIndex))
                        return false;
                    hasParent[edge.mIndex] = true;
                    autoplay[edge.mIndex] = autoplay[i];
                    uv[edge.mIndex] = uv[i];
                    materials[edge.mIndex] = colors;
                    specular[edge.mIndex] = specular[i];
                    emissiveOnly[edge.mIndex] = emissiveOnly[i];
                }
                if (const auto* geometry = dynamic_cast<const Nif::NiGeometry*>(&object))
                {
                    if (!node.mSurface)
                        node.mSurface = std::make_unique<Render::Surface>();
                    if (emissiveOnly[i])
                    {
                        colors.mDiffuse = { 0, 0, 0, colors.mDiffuse.a };
                        colors.mAmbient = {};
                        colors.mVertexMode = 0;
                    }
                    if (legacy || !specular[i])
                        colors.mSpecular = {};
                    node.mSurface->mColors = colors;
                    auto mesh = Render::makeActorMesh(Nif::describeMesh(*geometry), uv[i]);
                    finishMesh(*mesh);
                    node.mMesh = std::move(mesh);
                }
            }
            return true;
        }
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
            if (!mesh || mesh->mBounds.mRadius < 0.)
                return;
            if (!mDynamicBounds)
            {
                for (const auto& point : mesh->mPositions)
                {
                    const glm::dvec3 p(world * glm::dvec4(point, 1.));
                    mMin = valid ? glm::min(mMin, p) : p;
                    mMax = valid ? glm::max(mMax, p) : p;
                    valid = true;
                }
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

    std::shared_ptr<SceneModel> SceneModel::instantiate() const
    {
        auto instance = std::make_shared<SceneModel>();
        instance->mDynamicBounds = true;
        instance->mNames = mNames;
        instance->mTracks = mTracks;
        instance->mSwitches = mSwitches;
        instance->mBillboard = mBillboard;
        instance->mMin = mMin;
        instance->mMax = mMax;
        instance->mScene.mRoots = mScene.mRoots;
        instance->mScene.mMask = mScene.mMask;
        instance->mScene.mNodes.reserve(mScene.mNodes.size());
        for (const auto& source : mScene.mNodes)
        {
            auto& node = instance->mScene.mNodes.emplace_back();
            node.mId = source.mId;
            node.mMask = source.mMask;
            node.mChildren = source.mChildren;
            node.mLocal = source.mLocal;
            node.mAbsolute = source.mAbsolute;
            node.mMesh = source.mMesh;
            if (source.mSurface)
                node.mSurface = std::make_unique<Render::Surface>(*source.mSurface);
        }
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
        if (std::ranges::none_of(
                result->mScene.mNodes, [](const auto& node) { return node.mMesh && !node.mMesh->mIndices.empty(); }))
            return {};
        result->updateBounds();
        return result;
    }
}
