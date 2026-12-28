#include "colladascene.hpp"

#include "depth.hpp"
#include "material.hpp"
#include "riggeometryosgaextension.hpp"
#include "textureimage.hpp"

#include <components/asset/collada.hpp>
#include <components/misc/osguservalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/vfs/manager.hpp>

#include <assimp/scene.h>

#include <osg/AlphaFunc>
#include <osg/BlendFunc>
#include <osg/Geometry>
#include <osg/Texture2D>
#include <osgAnimation/BasicAnimationManager>
#include <osgAnimation/Bone>
#include <osgAnimation/RigGeometry>
#include <osgAnimation/Skeleton>
#include <osgAnimation/StackedMatrixElement>
#include <osgAnimation/UpdateBone>

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <type_traits>

namespace SceneUtil
{
    namespace
    {
        std::string boneName(const aiString& value)
        {
            return Misc::StringUtils::underscoresToSpaces(value.C_Str());
        }

        osg::Matrixf matrix(const aiMatrix4x4& value)
        {
            // Assimp uses column vectors. The scene update visitor uses row vectors.
            osg::Matrixf result;
            for (unsigned row = 0; row < 4; ++row)
                for (unsigned col = 0; col < 4; ++col)
                    result(col, row) = value[row][col];
            return result;
        }

        template <class Key, class Value>
        Value sample(const Key* keys, unsigned count, double time, Value fallback)
        {
            if (!count)
                return fallback;
            const auto* next
                = std::upper_bound(keys, keys + count, time, [](double t, const Key& key) { return t < key.mTime; });
            if (next == keys)
                return keys->mValue;
            const auto& previous = next[-1];
            if (next == keys + count)
                return previous.mValue;
            const float t = static_cast<float>((time - previous.mTime) / (next->mTime - previous.mTime));
            if constexpr (std::is_same_v<Value, aiQuaternion>)
            {
                aiQuaternion result;
                aiQuaternion::Interpolate(result, previous.mValue, next->mValue, t);
                return result.Normalize();
            }
            else
                return previous.mValue * (1 - t) + next->mValue * t;
        }

        osg::ref_ptr<osgAnimation::Animation> animation(const aiAnimation& input, const aiNode& root)
        {
            osg::ref_ptr<osgAnimation::Animation> result = new osgAnimation::Animation;
            result->setName(input.mName.length ? input.mName.C_Str() : "idle");
            const double rate = input.mTicksPerSecond > 0 ? input.mTicksPerSecond : 1;
            for (unsigned i = 0; i < input.mNumChannels; ++i)
            {
                const auto& source = *input.mChannels[i];
                auto* node = root.FindNode(source.mNodeName);
                if (!node)
                    continue;
                aiVector3D scale, position;
                aiQuaternion rotation;
                node->mTransformation.Decompose(scale, rotation, position);
                std::set<double> times;
                for (unsigned j = 0; j < source.mNumPositionKeys; ++j)
                    times.insert(source.mPositionKeys[j].mTime);
                for (unsigned j = 0; j < source.mNumRotationKeys; ++j)
                    times.insert(source.mRotationKeys[j].mTime);
                for (unsigned j = 0; j < source.mNumScalingKeys; ++j)
                    times.insert(source.mScalingKeys[j].mTime);
                if (times.empty())
                    continue;
                osg::ref_ptr<osgAnimation::MatrixLinearChannel> channel = new osgAnimation::MatrixLinearChannel;
                channel->setName("transform");
                channel->setTargetName(boneName(source.mNodeName));
                auto* keys = channel->getOrCreateSampler()->getOrCreateKeyframeContainer();
                for (double time : times)
                {
                    const aiMatrix4x4 local(sample(source.mScalingKeys, source.mNumScalingKeys, time, scale),
                        sample(source.mRotationKeys, source.mNumRotationKeys, time, rotation),
                        sample(source.mPositionKeys, source.mNumPositionKeys, time, position));
                    keys->push_back(osgAnimation::MatrixKeyframe(time / rate, matrix(local)));
                }
                result->addChannel(channel);
            }
            return result;
        }

        VFS::Path::Normalized texturePath(
            const aiString& source, VFS::Path::NormalizedView model, const VFS::Manager& vfs)
        {
            VFS::Path::Normalized path(source.C_Str());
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

        void material(osg::StateSet& state, const aiMaterial& source, VFS::Path::NormalizedView path,
            Resource::ImageManager& images)
        {
            state.setName(source.GetName().C_Str());
            osg::ref_ptr<Material> value = new Material;
            aiColor4D diffuse(1, 1, 1, 1), ambient, emissive, specular;
            source.Get(AI_MATKEY_COLOR_DIFFUSE, diffuse);
            source.Get(AI_MATKEY_COLOR_AMBIENT, ambient);
            source.Get(AI_MATKEY_COLOR_EMISSIVE, emissive);
            source.Get(AI_MATKEY_COLOR_SPECULAR, specular);
            float opacity = 1;
            source.Get(AI_MATKEY_OPACITY, opacity);
            value->setDiffuse({ diffuse.r, diffuse.g, diffuse.b, diffuse.a * opacity });
            value->setAmbient({ ambient.r, ambient.g, ambient.b, ambient.a });
            value->setEmission({ emissive.r, emissive.g, emissive.b, emissive.a });
            value->setSpecular({ specular.r, specular.g, specular.b, specular.a });
            float shine = 0;
            source.Get(AI_MATKEY_SHININESS, shine);
            value->setShininess(std::clamp(shine, 0.f, 128.f));
            state.setAttribute(value);
            int twoSided = 0;
            if (source.Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS && twoSided)
                state.setMode(GL_CULL_FACE, osg::StateAttribute::OFF);
            if (diffuse.a * opacity < 1 || source.GetTextureCount(aiTextureType_OPACITY))
            {
                state.setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));
                state.setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
                osg::ref_ptr<AutoDepth> depth = new AutoDepth;
                depth->setWriteMask(false);
                state.setAttributeAndModes(depth, osg::StateAttribute::ON);
            }
            unsigned stage = 0;
            for (const auto& [type, name] :
                { std::pair{ aiTextureType_DIFFUSE, "diffuseMap" }, std::pair{ aiTextureType_EMISSIVE, "emissiveMap" },
                    std::pair{ aiTextureType_NORMALS, "normalMap" },
                    std::pair{ aiTextureType_SPECULAR, "specularMap" } })
            {
                aiString file;
                aiTextureMapMode wrap[3]{};
                if (source.GetTexture(type, 0, &file, nullptr, nullptr, nullptr, nullptr, wrap) != AI_SUCCESS)
                    continue;
                auto pixels = images.getImage(texturePath(file, path, *images.getVFS()));
                osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D(textureImage(std::move(pixels)));
                texture->setName(name);
                for (unsigned axis = 0; axis < 2; ++axis)
                    texture->setWrap(axis ? osg::Texture::WRAP_T : osg::Texture::WRAP_S,
                        wrap[axis] == aiTextureMapMode_Wrap ? osg::Texture::REPEAT : osg::Texture::CLAMP_TO_EDGE);
                state.setTextureAttributeAndModes(stage++, texture, osg::StateAttribute::ON);
            }
        }

        void alphaTest(osg::StateSet& state, const std::vector<std::string>& descriptions)
        {
            static const std::map<std::string, osg::AlphaFunc::ComparisonFunction> modes{
                { "ALWAYS", osg::AlphaFunc::ALWAYS }, { "LESS", osg::AlphaFunc::LESS },
                { "EQUAL", osg::AlphaFunc::EQUAL }, { "LEQUAL", osg::AlphaFunc::LEQUAL },
                { "GREATER", osg::AlphaFunc::GREATER }, { "NOTEQUAL", osg::AlphaFunc::NOTEQUAL },
                { "GEQUAL", osg::AlphaFunc::GEQUAL }, { "NEVER", osg::AlphaFunc::NEVER }
            };
            for (const auto& text : descriptions)
            {
                std::istringstream stream(text);
                std::string tag, mode, materialName;
                float cutoff;
                if (stream >> tag >> mode >> cutoff >> materialName && tag == "alphatest"
                    && materialName == state.getName() && modes.contains(mode))
                    state.setAttributeAndModes(new osg::AlphaFunc(modes.at(mode), cutoff), osg::StateAttribute::ON);
            }
        }

        osg::ref_ptr<osg::Drawable> geometry(const aiMesh& mesh)
        {
            osg::ref_ptr<osg::Geometry> result = new osg::Geometry;
            result->setName(mesh.mName.C_Str());
            auto vertices = [&](const aiVector3D* data) {
                osg::ref_ptr<osg::Vec3Array> array = new osg::Vec3Array;
                array->reserve(mesh.mNumVertices);
                for (unsigned i = 0; i < mesh.mNumVertices; ++i)
                    array->push_back({ data[i].x, data[i].y, data[i].z });
                return array;
            };
            result->setVertexArray(vertices(mesh.mVertices));
            if (mesh.HasNormals())
                result->setNormalArray(vertices(mesh.mNormals), osg::Array::BIND_PER_VERTEX);
            if (mesh.HasVertexColors(0))
            {
                osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;
                for (unsigned i = 0; i < mesh.mNumVertices; ++i)
                {
                    const auto& c = mesh.mColors[0][i];
                    colors->push_back({ c.r, c.g, c.b, c.a });
                }
                result->setColorArray(colors, osg::Array::BIND_PER_VERTEX);
            }
            for (unsigned channel = 0; channel < mesh.GetNumUVChannels(); ++channel)
            {
                osg::ref_ptr<osg::Vec2Array> uv = new osg::Vec2Array;
                for (unsigned i = 0; i < mesh.mNumVertices; ++i)
                {
                    const auto& point = mesh.mTextureCoords[channel][i];
                    uv->push_back({ point.x, 1.f - point.y });
                }
                result->setTexCoordArray(channel, uv);
            }
            const unsigned mode = mesh.mPrimitiveTypes & aiPrimitiveType_TRIANGLE ? GL_TRIANGLES
                : mesh.mPrimitiveTypes & aiPrimitiveType_LINE                     ? GL_LINES
                                                                                  : GL_POINTS;
            osg::ref_ptr<osg::DrawElementsUInt> indices = new osg::DrawElementsUInt(mode);
            for (unsigned i = 0; i < mesh.mNumFaces; ++i)
            {
                const auto& face = mesh.mFaces[i];
                indices->insert(indices->end(), face.mIndices, face.mIndices + face.mNumIndices);
            }
            result->addPrimitiveSet(indices);
            if (!mesh.HasBones())
                return result;
            osg::ref_ptr<osgAnimation::RigGeometry> rig = new osgAnimation::RigGeometry;
            rig->setName(mesh.mName.C_Str());
            rig->setSourceGeometry(result);
            osg::ref_ptr<osgAnimation::VertexInfluenceMap> influences = new osgAnimation::VertexInfluenceMap;
            for (unsigned i = 0; i < mesh.mNumBones; ++i)
            {
                const auto& bone = *mesh.mBones[i];
                auto& weights = (*influences)[boneName(bone.mName)];
                weights.setName(boneName(bone.mName));
                for (unsigned j = 0; j < bone.mNumWeights; ++j)
                    weights.emplace_back(bone.mWeights[j].mVertexId, bone.mWeights[j].mWeight);
            }
            rig->setInfluenceMap(influences);
            rig->copyFrom(*result);
            osg::ref_ptr<RigGeometryHolder> holder = new RigGeometryHolder(*rig, osg::CopyOp::DEEP_COPY_ALL);
            holder->setName(mesh.mName.C_Str());
            return holder;
        }
    }

    osg::ref_ptr<osg::Node> instantiateCollada(
        const Asset::Collada& asset, VFS::Path::NormalizedView path, Resource::ImageManager& images)
    {
        const auto& scene = *asset.mScene;
        std::map<std::string, aiMatrix4x4, std::less<>> binds;
        for (unsigned i = 0; i < scene.mNumMeshes; ++i)
        {
            const auto& mesh = *scene.mMeshes[i];
            for (unsigned j = 0; j < mesh.mNumBones; ++j)
                binds.emplace(mesh.mBones[j]->mName.C_Str(), mesh.mBones[j]->mOffsetMatrix);
        }
        const bool animated = !binds.empty() || scene.HasAnimations();
        osg::ref_ptr<osg::Group> result = new osg::Group;
        osg::ref_ptr<osg::Group> parent = result;
        if (animated)
        {
            osg::ref_ptr<osgAnimation::Skeleton> skeleton = new osgAnimation::Skeleton;
            skeleton->setDefaultUpdateCallback();
            result->addChild(skeleton);
            parent = skeleton;
        }
        std::vector<osg::ref_ptr<RigGeometryHolder>> attachments;
        auto attach = [&](auto&& self, const aiNode& node, osg::Group& group, bool bodyPart) -> void {
            const std::string name = node.mName.C_Str();
            osg::ref_ptr<osg::MatrixTransform> target;
            if (animated)
            {
                osg::ref_ptr<osgAnimation::Bone> bone = new osgAnimation::Bone;
                if (auto it = binds.find(name); it != binds.end())
                    bone->setInvBindMatrixInSkeletonSpace(matrix(it->second));
                osg::ref_ptr<osgAnimation::UpdateBone> update = new osgAnimation::UpdateBone(boneName(node.mName));
                update->getStackedTransforms().push_back(
                    new osgAnimation::StackedMatrixElement("transform", matrix(node.mTransformation)));
                bone->setUpdateCallback(update);
                target = bone;
            }
            else
                target = new osg::MatrixTransform;
            target->setName(animated ? boneName(node.mName) : name);
            if (Misc::StringUtils::ciEqual(name, "Collision"))
                target->setNodeMask(0);
            target->setMatrix(matrix(node.mTransformation));
            const auto descriptions = asset.mDescriptions.find(name);
            if (descriptions != asset.mDescriptions.end())
            {
                target->setDescriptions(descriptions->second);
                for (const auto& text : descriptions->second)
                    bodyPart |= text == "bodypart" || text.starts_with("bodypart ");
            }
            group.addChild(target);
            for (unsigned i = 0; i < node.mNumMeshes; ++i)
            {
                const auto& mesh = *scene.mMeshes[node.mMeshes[i]];
                auto drawable = geometry(mesh);
                auto& state = *drawable->getOrCreateStateSet();
                material(state, *scene.mMaterials[mesh.mMaterialIndex], path, images);
                if (descriptions != asset.mDescriptions.end())
                    alphaTest(state, descriptions->second);
                if (bodyPart && mesh.HasBones())
                    attachments.emplace_back(static_cast<RigGeometryHolder*>(drawable.get()));
                else
                    target->addChild(drawable);
            }
            for (unsigned i = 0; i < node.mNumChildren; ++i)
                self(self, *node.mChildren[i], *target, bodyPart);
        };
        attach(attach, *scene.mRootNode, *parent, false);
        if (!attachments.empty())
        {
            // Body parts attach to the character's skeleton instead of retaining the source rig.
            result->removeChildren(0, result->getNumChildren());
            for (auto& holder : attachments)
            {
                osg::ref_ptr<osg::MatrixTransform> socket = new osg::MatrixTransform;
                holder->setBodyPart(true);
                auto* geometry = holder->getGeometry(0);
                holder->getOrCreateUserDataContainer()->addUserObject(geometry);
                socket->getOrCreateUserDataContainer()->addUserObject(geometry);
                result->getOrCreateUserDataContainer()->addUserObject(geometry);
                socket->addChild(holder);
                result->addChild(socket);
            }
        }
        auto& state = *result->getOrCreateStateSet();
        state.addUniform(new osg::Uniform("envMapColor", osg::Vec4f(1, 1, 1, 1)));
        state.addUniform(new osg::Uniform("useFalloff", false));
        state.addUniform(new osg::Uniform("distortionStrength", 0.f));
        result->setUserValue(Misc::OsgUserValues::sFileHash, asset.mHash);
        if (scene.HasAnimations())
        {
            osg::ref_ptr<osgAnimation::BasicAnimationManager> manager = new osgAnimation::BasicAnimationManager;
            for (unsigned i = 0; i < scene.mNumAnimations; ++i)
                manager->registerAnimation(animation(*scene.mAnimations[i], *scene.mRootNode));
            result->setUpdateCallback(manager);
        }
        return result;
    }
}
