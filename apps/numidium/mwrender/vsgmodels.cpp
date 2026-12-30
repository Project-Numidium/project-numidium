#include "vsgmodels.hpp"
#include "vsgviews.hpp"

#include "vsgtextures.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/materialrules.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/render/hierarchy.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/niffilemanager.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>
#include <future>
#include <mutex>
#include <set>

#include "indirect.vert.hpp"
#include "interior.frag.hpp"
#include "interior.vert.hpp"

namespace MWRender
{
    namespace
    {
        template <class Matrix>
        vsg::dmat4 transform(const Matrix& matrix)
        {
            vsg::dmat4 result;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    result[i][j] = matrix[i][j];
            return result;
        }

        // Static interiors normally flatten the entire transform path. Preserve just
        // the paths carrying an autonomous controller, without retaining the NIF.
        std::function<vsg::dmat4(float)> motion(const Nif::NIFFile& file, Render::ScenePath path)
        {
            struct Step
            {
                glm::dmat4 mBind;
                std::optional<Nif::ControllerTime> mClock;
                std::optional<Nif::TransformTrack> mTrack;
                std::optional<Nif::PathSampler> mPath;
            };
            std::vector<Step> steps;
            bool animated = false;
            for (const auto* node : path)
            {
                auto& step = steps.emplace_back();
                step.mBind = node->mLocal.value_or(glm::dmat4(1));
                const auto& object = static_cast<const Nif::NiAVObject&>(*file.mRecords[node->mId - 1]);
                size_t remaining = file.mRecords.size();
                for (auto link = object.mController; remaining && !link.empty(); link = link->mNext, --remaining)
                {
                    if (!link->isActive() || Nif::managed(link.get()))
                        continue;
                    if (const auto* key = dynamic_cast<const Nif::NiKeyframeController*>(link.getPtr()))
                    {
                        if (!key->mInterpolator.empty()
                            && key->mInterpolator->mRecordType != Nif::RC_NiTransformInterpolator
                            && key->mInterpolator->mRecordType != Nif::RC_NiPathInterpolator)
                            continue;
                        step.mTrack.emplace(key);
                    }
                    else if (const auto* curve = dynamic_cast<const Nif::NiPathController*>(link.getPtr()))
                        step.mPath.emplace(*curve);
                    else
                        continue;
                    step.mClock.emplace(link.getPtr());
                    animated = true;
                    break;
                }
            }
            if (!animated)
                return {};
            return [steps = std::move(steps)](float time) {
                glm::dmat4 world(1.);
                for (const auto& step : steps)
                {
                    auto local = step.mBind;
                    if (step.mClock)
                    {
                        const auto t = step.mClock->calculate(time);
                        const auto sample = step.mPath ? step.mPath->sample(t) : step.mTrack->sample(t);
                        if (sample.mTranslation)
                            local[3] = glm::dvec4(*sample.mTranslation, 1.);
                        if (sample.mRotation || sample.mScale)
                        {
                            const auto rotation = glm::mat3_cast(sample.mRotation.value_or(glm::dquat(1, 0, 0, 0)));
                            for (int axis = 0; axis < 3; ++axis)
                            {
                                const auto v = glm::dvec3(local[axis]);
                                const double length = glm::length(v);
                                const auto direction = sample.mRotation || length < 1e-9 ? rotation[axis] : v / length;
                                local[axis]
                                    = glm::dvec4(direction * (sample.mScale ? double(*sample.mScale) : length), 0.);
                            }
                        }
                    }
                    world *= local;
                }
                return transform(world);
            };
        }

        struct Properties
        {
            bool mVariantNormals;
            bool mLegacy = false;
            bool mMarkers = false;
            bool mSpecular = true;
            const Nif::NiVertexColorProperty* mVertexColor = nullptr;

            explicit Properties(const Nif::NIFFile& file, const Nif::NiAVObject& root)
                : mVariantNormals(Nif::usesVariantNormals(file.mVersion))
                , mLegacy(file.mVersion <= Nif::NIFFile::NIFVersion::VER_MW)
            {
                for (const auto& extra : root.getExtraList())
                {
                    if (extra.empty())
                        continue;
                    if (extra->mRecordType == Nif::RC_NiStringExtraData)
                        mMarkers |= static_cast<const Nif::NiStringExtraData*>(extra.getPtr())->mData == "MRK";
                    if (extra->mRecordType == Nif::RC_BSXFlags)
                        mMarkers |= (static_cast<const Nif::NiIntegerExtraData*>(extra.getPtr())->mData & 32) != 0;
                }
            }

            bool skipGeometry(std::string_view name) const
            {
                using Misc::StringUtils::ciStartsWith;
                if (mLegacy)
                    return (mMarkers && ciStartsWith(name, "tri editormarker")) || ciStartsWith(name, "shadow")
                        || ciStartsWith(name, "tri shadow");
                return mMarkers && (ciStartsWith(name, "EditorMarker") || ciStartsWith(name, "VisibilityEditorMarker"));
            }

            const Nif::NiMaterialProperty* mMaterial = nullptr;
            const Nif::NiTexturingProperty* mTextures = nullptr;
            const Nif::NiAlphaProperty* mAlpha = nullptr;
            const Nif::NiZBufferProperty* mDepth = nullptr;
            Nif::NiStencilProperty::DrawMode mFaces = Nif::NiStencilProperty::DrawMode::Default;

            void inherit(const Nif::NiAVObject& node)
            {
                for (const auto& prop : node.mProperties)
                {
                    if (prop.empty())
                        continue;
                    if (const auto* material = dynamic_cast<const Nif::NiMaterialProperty*>(prop.getPtr()))
                        mMaterial = material;
                    else if (const auto* vertexColor = dynamic_cast<const Nif::NiVertexColorProperty*>(prop.getPtr()))
                        mVertexColor = vertexColor;
                    else if (const auto* specular = dynamic_cast<const Nif::NiSpecularProperty*>(prop.getPtr()))
                        mSpecular = specular->mEnable;
                    else if (const auto* textures = dynamic_cast<const Nif::NiTexturingProperty*>(prop.getPtr()))
                        mTextures = textures;
                    else if (const auto* alpha = dynamic_cast<const Nif::NiAlphaProperty*>(prop.getPtr()))
                        mAlpha = alpha;
                    else if (const auto* depth = dynamic_cast<const Nif::NiZBufferProperty*>(prop.getPtr()))
                        mDepth = depth;
                    else if (const auto* stencil = dynamic_cast<const Nif::NiStencilProperty*>(prop.getPtr()))
                        mFaces = stencil->mDrawMode;
                }
            }

            bool blended() const { return mAlpha && mAlpha->useAlphaBlending(); }
        };

        VkBlendFactor blendFactor(int value)
        {
            constexpr VkBlendFactor factors[] = { VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_SRC_COLOR,
                VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
                VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA,
                VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE };
            return static_cast<size_t>(value) < std::size(factors) ? factors[value] : VK_BLEND_FACTOR_ONE;
        }

        template <class Array, size_t N>
        vsg::ref_ptr<Array> attribute(
            Render::FloatStream<N> stream, uint32_t count, typename Array::value_type fallback = {})
        {
            static_assert(sizeof(typename Array::value_type) == N * sizeof(float));
            auto result = Array::create(count, fallback);
            if (stream.mBytes.size() == result->dataSize())
                std::memcpy(result->dataPointer(), stream.mBytes.data(), result->dataSize());
            return result;
        }

        // The coarsest mip provides a stable material colour without a GPU readback.
        vsg::vec3 averageColour(const vsg::ImageInfo& image, float fallback)
        {
            const auto& pixels = image.imageView->image->data;
            if (!pixels || !pixels->dataPointer())
                return vsg::vec3(fallback, fallback, fallback);
            const auto* bytes = static_cast<const unsigned char*>(pixels->dataPointer());
            const size_t size = pixels->dataSize();
            const auto format = pixels->properties.format;
            if (format == VK_FORMAT_R8G8B8A8_UNORM && size >= 4)
            {
                const auto* p = bytes + size - 4;
                return vsg::vec3(p[0], p[1], p[2]) / 255.f;
            }
            if (size >= 8 && (format == VK_FORMAT_BC1_RGB_UNORM_BLOCK || format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK
                                 || format == VK_FORMAT_BC2_UNORM_BLOCK || format == VK_FORMAT_BC3_UNORM_BLOCK))
            {
                const auto* p = bytes + size - 8;
                const auto endpoint = [](unsigned value) {
                    return vsg::vec3((value >> 11) / 31.f, ((value >> 5) & 63) / 63.f, (value & 31) / 31.f);
                };
                return (endpoint(p[0] + 256 * p[1]) + endpoint(p[2] + 256 * p[3])) * .5f;
            }
            return { fallback, fallback, fallback };
        }

        vsg::ref_ptr<vsg::ushortArray> triangles(const Render::MeshView& mesh)
        {
            const auto indices = Render::triangleIndices(mesh);
            if (indices.empty())
                return {};
            auto result = vsg::ushortArray::create(static_cast<uint32_t>(indices.size()));
            std::copy(indices.begin(), indices.end(), result->begin());
            return result;
        }

        vsg::vec4 color(const Render::Color& value)
        {
            return { value[0], value[1], value[2], value[3] };
        }

        class Builder
        {
            const VFS::Manager& mVfs;
            VsgTextures mTextures;
            std::string mNormalSuffix;
            Resource::ImageManager* mAssets;
            bool mIndirect;
            vsg::ref_ptr<vsg::ShaderStage> mInstanced;
            vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ShaderStages mStages;
            using Key = std::tuple<int, int, bool, bool, Nif::NiStencilProperty::DrawMode>;
            std::map<Key, vsg::ref_ptr<vsg::BindGraphicsPipeline>> mPipelines;
            using Material = std::tuple<const vsg::ImageInfo*, const vsg::ImageInfo*, const vsg::ImageInfo*,
                const vsg::ImageInfo*, std::array<uint32_t, 20>>;
            std::map<Material, vsg::ref_ptr<vsg::BindDescriptorSet>> mMaterials;
            std::mutex mCacheMutex;

            vsg::ref_ptr<vsg::BindGraphicsPipeline> pipeline(const Properties& props)
            {
                const int src = props.blended() ? props.mAlpha->sourceBlendMode() : -1;
                const int dst = props.blended() ? props.mAlpha->destinationBlendMode() : -1;
                const bool test = !props.mDepth || props.mDepth->depthTest();
                const bool write = props.mDepth ? props.mDepth->depthWrite() : !props.blended();
                auto& result = mPipelines[{ src, dst, test, write, props.mFaces }];
                if (result)
                    return result;

                auto input = vsg::VertexInputState::create();
                constexpr VkFormat formats[] = { VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                    VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_SFLOAT };
                constexpr uint32_t strides[] = { 12, 12, 16, 8, 8 };
                for (uint32_t i = 0; i < std::size(formats); ++i)
                {
                    input->vertexBindingDescriptions.push_back({ i, strides[i], VK_VERTEX_INPUT_RATE_VERTEX });
                    input->vertexAttributeDescriptions.push_back({ i, i, formats[i], 0 });
                }
                auto stages = mStages;
                if (mIndirect && !props.blended())
                {
                    stages[0] = mInstanced;
                    input->vertexBindingDescriptions.push_back({ 5, 64, VK_VERTEX_INPUT_RATE_INSTANCE });
                    for (uint32_t i = 0; i < 4; ++i)
                        input->vertexAttributeDescriptions.push_back(
                            { 5 + i, 5, VK_FORMAT_R32G32B32A32_SFLOAT, 16 * i });
                }
                auto raster = vsg::RasterizationState::create();
                if (props.mFaces == Nif::NiStencilProperty::DrawMode::Both)
                    raster->cullMode = VK_CULL_MODE_NONE;
                if (props.mFaces == Nif::NiStencilProperty::DrawMode::Clockwise)
                    raster->frontFace = VK_FRONT_FACE_CLOCKWISE;
                auto blend = vsg::ColorBlendState::create();
                if (props.blended())
                    configureSceneBlend(*blend, blendFactor(src), blendFactor(dst));
                auto depth = vsg::DepthStencilState::create();
                depth->depthTestEnable = test;
                depth->depthWriteEnable = write;
                auto states = vsg::GraphicsPipelineStates{ input, vsg::InputAssemblyState::create(), raster,
                    vsg::MultisampleState::create(), blend, depth };
                result = vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(mLayout, stages, states));
                return result;
            }

            struct Geometry
            {
                vsg::ref_ptr<vsg::Node> mNode;
                IndirectMesh* mMesh = nullptr;
                std::shared_ptr<const BounceMesh> mBounce;
                uint32_t mTriangles = 0;
            };

            Geometry geometry(const Render::MeshView& mesh, const Properties& props)
            {
                auto indices = triangles(mesh);
                if (!indices)
                    return {};

                const auto texture = [&](size_t role) -> std::optional<Render::TextureView> {
                    if (!props.mTextures)
                        return {};
                    return Nif::describeTexture(*props.mTextures, role);
                };
                auto base = texture(Nif::NiTexturingProperty::BaseTexture);
                auto glow = texture(Nif::NiTexturingProperty::GlowTexture);
                const auto count = static_cast<uint32_t>(mesh.mPositions.size());
                const auto uv = [&](const auto& view) {
                    const auto set = view && view->mUVSet < mesh.mTexCoords.size() ? view->mUVSet : 0;
                    return attribute<vsg::vec2Array>(
                        set < mesh.mTexCoords.size() ? mesh.mTexCoords[set] : Render::FloatStream<2>{}, count);
                };
                auto positions = attribute<vsg::vec3Array>(mesh.mPositions, count);
                auto coords = uv(base);
                vsg::ref_ptr<IndirectMesh> meshDraw;
                if (mIndirect && !props.blended())
                    meshDraw = IndirectMesh::create();
                vsg::ref_ptr<vsg::VertexIndexDraw> draw = meshDraw;
                if (!draw)
                    draw = vsg::VertexIndexDraw::create();
                draw->assignArrays(vsg::DataList{ positions, attribute<vsg::vec3Array>(mesh.mNormals, count),
                    attribute<vsg::vec4Array>(mesh.mColors, count, vsg::vec4(1, 1, 1, 1)), coords,
                    glow ? uv(glow) : coords });
                draw->assignIndices(indices);
                draw->indexCount = static_cast<uint32_t>(indices->size());
                draw->instanceCount = 1;
                const auto trianglesCount = draw->indexCount / 3;

                auto diffuse = mTextures.texture(base ? &*base : nullptr, false);
                auto normal = mTextures.normal(base ? &*base : nullptr,
                    props.mLegacy ? std::string_view(mNormalSuffix) : std::string_view{}, props.mVariantNormals);
                auto emission = mTextures.texture(glow ? &*glow : nullptr, true);
                auto values = vsg::vec4Array::create(5U);
                auto& data = *values;
                std::fill(data.begin(), data.end(), vsg::vec4{});
                data[0] = data[1] = vsg::vec4(1, 1, 1, 1);
                if (props.mMaterial)
                {
                    const auto material = Nif::describeMaterial(*props.mMaterial);
                    data[0] = color(material.mDiffuse);
                    data[1] = color(material.mAmbient);
                    data[2] = color(material.mEmissive);
                    data[2].w = material.mEmissiveMultiplier;
                    data[3] = color(material.mSpecular);
                    data[3].w = props.mSpecular && !props.mLegacy ? material.mShininess : 0.f;
                }
                if (props.mAlpha && props.mAlpha->useAlphaTesting())
                {
                    data[4].x = static_cast<float>(props.mAlpha->alphaTestMode());
                    data[4].y = props.mAlpha->mThreshold / 255.f;
                }
                data[4].z = normal ? 1.f : 0.f;
                using Mode = Nif::NiVertexColorProperty::VertexMode;
                auto mode = props.mVertexColor ? props.mVertexColor->mVertexMode : Mode::VertMode_SrcAmbDif;
                const bool unlit = props.mVertexColor
                    && props.mVertexColor->mLightingMode == Nif::NiVertexColorProperty::LightMode::LightMode_Emissive;
                if (props.mVariantNormals && normal)
                    mode = Mode::VertMode_SrcAmbDif;
                else if (unlit && mode == Mode::VertMode_SrcAmbDif)
                    mode = Mode::VertMode_SrcIgnore;
                Nif::applyMaterialRules(data[0], data[1], data[3], props.mVariantNormals, bool(normal), unlit);
                data[4].w = mesh.mColors.size() == count ? static_cast<float>(mode) : 0.f;
                if (props.blended())
                    data[4].w += blendFactor(props.mAlpha->destinationBlendMode()) == VK_BLEND_FACTOR_ONE ? 8.f : 4.f;
                if (props.blended() && props.mAlpha->noSorter())
                    data[4].w += 16.f; // This material bypasses the sorted transparency bin.
                auto packed = mTextures.texture(nullptr, false);
                if (base)
                {
                    if (const auto* path = std::get_if<std::string_view>(&base->mSource); path && !path->empty())
                    {
                        const auto name = Misc::ResourceHelpers::correctTexturePath(VFS::Path::Normalized(*path), mVfs);
                        if (auto map = mTextures.materialMap(name.value(), base->mWrapS, base->mWrapT))
                        {
                            packed = map;
                            data[4].w += 32.f;
                        }
                        if (mAssets && mAssets->isFoliage(name.value()))
                            data[4].w += 64.f;
                    }
                }
                if (!normal)
                    normal = mTextures.texture(nullptr, false);
                // Key the exact shader payload, including alpha tests, glow and vertex color mode.
                // Do not compare floats numerically or merge samplers with different wrapping.
                Material key{ diffuse.get(), normal.get(), emission.get(), packed.get(), {} };
                std::memcpy(std::get<4>(key).data(), values->dataPointer(), sizeof(std::get<4>(key)));
                auto state = vsg::StateGroup::create();
                {
                    std::lock_guard lock(mCacheMutex);
                    state->add(pipeline(props));
                    auto& binding = mMaterials[key];
                    if (!binding)
                    {
                        vsg::Descriptors descriptors{ mLights, vsg::DescriptorBuffer::create(values, 1),
                            vsg::DescriptorImage::create(diffuse, 2), vsg::DescriptorImage::create(normal, 3),
                            vsg::DescriptorImage::create(emission, 4), vsg::DescriptorImage::create(packed, 7) };
                        binding = vsg::BindDescriptorSet::create(
                            VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 1, descriptors);
                    }
                    state->add(binding);
                }
                state->addChild(draw);
                vsg::dbox box;
                for (const auto& position : *positions)
                    box.add(vsg::dvec3(position));
                const auto center = (box.min + box.max) * 0.5;
                const vsg::dsphere sphere(center, vsg::length(box.max - center));
                std::shared_ptr<BounceMesh> patch;
                if (!props.blended() && data[4].x == 0)
                {
                    patch = std::make_shared<BounceMesh>();
                    patch->mPositions = positions;
                    patch->mIndices = indices;
                    patch->mAlbedo = averageColour(*diffuse, .62f) * data[0].xyz;
                    patch->mEmission = averageColour(*emission, 0.f) + data[2].xyz * data[2].w;
                }
                if (meshDraw)
                {
                    meshDraw->mSphere = sphere;
                    if ((!props.mAlpha || !props.mAlpha->useAlphaTesting())
                        && (!props.mDepth || (props.mDepth->depthTest() && props.mDepth->depthWrite())))
                    {
                        using Faces = Nif::NiStencilProperty::DrawMode;
                        meshDraw->occluders(*positions, *indices,
                            props.mFaces == Faces::Both            ? 0.f
                                : props.mFaces == Faces::Clockwise ? 1.f
                                                                   : -1.f);
                    }
                    return { state, meshDraw.get(), patch, trianglesCount };
                }
                if (props.blended() && !props.mAlpha->noSorter())
                    return { vsg::DepthSorted::create(transparentBin, sphere, state), nullptr, patch, trianglesCount };
                return { vsg::CullNode::create(sphere, state), nullptr, patch, trianglesCount };
            }

        public:
            Builder(const VFS::Manager& vfs, std::string_view normalSuffix, vsg::ref_ptr<vsg::vec4Array> lights,
                bool indirect, Resource::ImageManager* assets)
                : mVfs(vfs)
                , mTextures(vfs)
                , mNormalSuffix(normalSuffix)
                , mAssets(assets)
                , mIndirect(indirect)
                , mInstanced(vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                      vsg::ShaderModule::SPIRV(std::begin(indirect_vert), std::end(indirect_vert))))
                , mLights(vsg::DescriptorBuffer::create(lights, 0))
            {
                vsg::DescriptorSetLayoutBindings bindings;
                for (uint32_t i = 0; i < 5; ++i)
                    bindings.push_back(
                        { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
                bindings.push_back(
                    { 7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
                mLayout = vsg::PipelineLayout::create(
                    vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
                mStages = { vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                vsg::ShaderModule::SPIRV(std::begin(interior_vert), std::end(interior_vert))),
                    vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                        vsg::ShaderModule::SPIRV(std::begin(interior_frag), std::end(interior_frag))) };
                addShadowStage(mStages);
            }

            void prune()
            {
                std::erase_if(mMaterials, [](const auto& item) { return item.second->referenceCount() == 1; });
                mTextures.prune();
            }
            size_t materials() const { return mMaterials.size(); }
            size_t textures() const { return mTextures.size(); }

            template <class Emit>
            void append(const Nif::NIFFile& file, const Emit& emit)
            {
                const bool autoplay = Nif::autoPlay(file);
                const auto scene = Nif::describeHierarchy(file);
                std::vector<Properties> stack;
                std::vector<unsigned> records;
                scene.traverse([&](size_t, Render::ScenePath path, const glm::dmat4& world) {
                    const auto index = static_cast<unsigned>(path.back()->mId - 1);
                    const auto& node = static_cast<const Nif::NiAVObject&>(*file.mRecords[index]);
                    records.resize(path.size());
                    records.back() = index;
                    while (stack.size() >= path.size())
                        stack.pop_back();
                    auto props = stack.empty() ? Properties(file, node) : stack.back();
                    props.inherit(node);
                    stack.push_back(props);
                    if (const auto* shape = dynamic_cast<const Nif::NiGeometry*>(&node);
                        shape && !props.skipGeometry(shape->mName))
                    {
                        if (auto draw = geometry(Nif::describeMesh(*shape), props); draw.mNode)
                            emit(transform(world), records, draw,
                                autoplay ? motion(file, path) : std::function<vsg::dmat4(float)>{});
                    }
                });
            }
        };

        vsg::dmat4 placementMatrix(const Physics::Transform& pose, float scale)
        {
            const auto& [x, y, z] = pose.mPosition;
            const auto& q = pose.mRotation;
            return vsg::translate(double(x), double(y), double(z)) * vsg::rotate(vsg::dquat(q[0], q[1], q[2], q[3]))
                * vsg::scale(double(scale));
        }
    }

    struct VsgModels::Cache : Builder
    {
        using Builder::Builder;
    };

    VsgModels::~VsgModels() = default;

    VsgModels::VsgModels(const VFS::Manager& vfs, Resource::NifFileManager& files,
        std::span<const EsmLoader::Placement> placements, std::string_view normalSuffix,
        vsg::ref_ptr<vsg::vec4Array> lights, vsg::ref_ptr<vsg::Camera> camera, Resource::ImageManager* assets)
        : mCache(std::make_unique<Cache>(vfs, normalSuffix, lights, camera.valid(), assets))
        , mCamera(camera)
    {
        populate(files, placements);
    }

    void VsgModels::populate(Resource::NifFileManager& files, std::span<const EsmLoader::Placement> placements)
    {
        auto& builder = *mCache;
        mAnimated.clear();
        mInstances.clear();
        mRoot->children.clear();
        mCompute->children.clear();
        if (mCamera)
        {
            mVisibility = VsgVisibility::create(mCamera, mVisibility.get());
            mCompute->addChild(mVisibility);
        }
        struct Pending
        {
            Instance::Draw* mDraw;
            vsg::dmat4 mMatrix;
        };
        std::map<const Shape*, std::vector<Pending>> batches;
        std::set<VFS::Path::Normalized> used;
        // Resolve stable slots before starting workers. Each job owns one shape list,
        // and only immutable NIF data crosses the resource-manager boundary.
        using Job = std::pair<VFS::Path::Normalized, std::vector<Shape>*>;
        std::vector<Job> jobs;
        std::vector<std::vector<Shape>*> resolved;
        resolved.reserve(placements.size());
        for (const auto& placement : placements)
        {
            const auto path = Misc::ResourceHelpers::correctMeshPath(placement.mModel);
            used.insert(path);
            auto [model, inserted] = mModels.try_emplace(path);
            resolved.push_back(&model->second);
            if (inserted)
                jobs.emplace_back(path, &model->second);
        }
        std::erase_if(mModels, [&](const auto& item) { return !used.contains(item.first); });
        builder.prune();
        std::atomic_size_t cursor = 0;
        const auto build = [&] {
            for (auto i = cursor.fetch_add(1); i < jobs.size(); i = cursor.fetch_add(1))
            {
                const auto& [path, shapes] = jobs[i];
                auto file = files.get(path);
                builder.append(*file, [&](const auto& bind, const auto& records, const auto& geometry, auto animation) {
                    shapes->push_back(
                        { bind, records, geometry.mNode, geometry.mMesh, std::move(animation), geometry.mTriangles,
                            geometry.mBounce });
                });
            }
        };
        // Join before publishing the grid, including on exceptions. Small edits stay inline.
        std::vector<std::future<void>> workers;
        for (size_t i = 0; i < std::min<size_t>(3, jobs.size() / 16); ++i)
            workers.push_back(std::async(std::launch::async, build));
        build();
        for (auto& worker : workers)
            worker.get();
        size_t placementIndex = 0;
        for (const auto& placement : placements)
        {
            const auto& shapes = *resolved[placementIndex++];
            if (shapes.empty())
                continue;
            auto [it, unique] = mInstances.try_emplace(placement.mId);
            if (!unique)
                throw std::runtime_error("Duplicate interior placement");
            auto& instance = it->second;
            instance.mShapes = shapes;
            instance.mDraws.reserve(instance.mShapes.size());
            instance.mScale = placement.mScale;
            const auto scale = placement.mScale;
            const auto& pos = placement.mPosition;
            const auto q = Misc::Convert::placementRotation(pos.rot);
            const auto matrix = vsg::translate(double(pos.pos[0]), double(pos.pos[1]), double(pos.pos[2]))
                * vsg::rotate(vsg::dquat(q.x, q.y, q.z, q.w)) * vsg::scale(double(scale));
            instance.mPlacement = matrix;
            for (const auto& shape : instance.mShapes)
            {
                if (shape.mMotion)
                    mAnimated.emplace_back(&instance, instance.mDraws.size());
                auto& draw = instance.mDraws.emplace_back();
                if (shape.mMesh)
                {
                    batches[&shape].push_back({ &draw, matrix * shape.mBind });
                    continue;
                }
                if (!instance.mVisible)
                    instance.mVisible = vsg::Switch::create();
                draw.mDirect = vsg::MatrixTransform::create(matrix * shape.mBind);
                draw.mDirect->addChild(shape.mGeometry);
                instance.mVisible->addChild(true, draw.mDirect);
            }
        }
        // Keep the placement order in each indirect batch, but group opaque
        // commands by pipeline and descriptor to reduce redundant state binds.
        std::vector<const Shape*> ordered;
        for (auto& [shape, entries] : batches)
            ordered.push_back(shape);
        std::ranges::sort(ordered, {}, [](const Shape* shape) {
            const auto& commands = static_cast<const vsg::StateGroup&>(*shape->mGeometry).stateCommands;
            return std::pair{ commands[0].get(), commands[1].get() };
        });
        for (const Shape* shape : ordered)
        {
            const auto& entries = batches.at(shape);
            mRoot->addChild(shape->mGeometry);
            mVisibility->batch(*shape->mMesh, static_cast<uint32_t>(entries.size()));
            for (const auto& entry : entries)
                entry.mDraw->mIndex = mVisibility->add(*shape->mMesh, entry.mMatrix);
        }
        for (const auto& [id, instance] : mInstances)
            if (instance.mVisible)
                mRoot->addChild(instance.mVisible);
        size_t triangles = 0;
        for (const auto& [path, model] : mModels)
            for (const auto& shape : model)
                triangles += shape.mTriangles;
        Log(Debug::Info) << "VSG scene: " << mInstances.size() << " instances, " << mModels.size() << " models, "
                         << triangles << " unique triangles, " << builder.textures() << " textures, "
                         << builder.materials() << " material sets, " << jobs.size() << " new models on "
                         << workers.size() + 1 << " threads";
    }

    void VsgModels::transformDraw(Instance& instance, size_t i, const vsg::dmat4& matrix)
    {
        auto& draw = instance.mDraws[i];
        if (draw.mDirect)
            draw.mDirect->matrix = matrix;
        else
            mVisibility->update(draw.mIndex, instance.mShapes[i].mMesh->mSphere, matrix, instance.mEnabled);
    }

    void VsgModels::gather(VsgBounce& field) const
    {
        for (const auto& [id, instance] : mInstances)
            if (instance.mEnabled)
                for (size_t i = 0; i < instance.mDraws.size(); ++i)
                    if (const auto& mesh = instance.mShapes[i].mBounce)
                    {
                        const auto& draw = instance.mDraws[i];
                        field.geometry(&draw, *mesh,
                            draw.mDirect ? draw.mDirect->matrix : vsg::dmat4(mVisibility->transform(draw.mIndex)));
                    }
    }

    void VsgModels::animate(float time)
    {
        for (const auto& [instance, index] : mAnimated)
        {
            if (!instance->mEnabled || !instance->mBindings.empty())
                continue;
            const auto& shape = instance->mShapes[index];
            transformDraw(*instance, index, instance->mPlacement * shape.mMotion(time));
        }
    }

    void VsgModels::update(std::uint32_t id, bool enabled, const Physics::Transform& pose, float scale)
    {
        const auto it = mInstances.find(id);
        if (it == mInstances.end())
            return;
        auto& instance = it->second;
        instance.mEnabled = enabled;
        if (instance.mVisible)
            instance.mVisible->setAllChildren(enabled);
        if (scale > 0)
            instance.mScale = scale;
        const auto matrix = instance.mPlacement = placementMatrix(pose, instance.mScale);
        for (size_t i = 0; i < instance.mShapes.size(); ++i)
            transformDraw(instance, i, matrix * instance.mShapes[i].mBind);
    }

    void VsgModels::updateParts(std::uint32_t id, std::span<const Physics::RigidState> parts)
    {
        const auto it = mInstances.find(id);
        if (it == mInstances.end())
            return;
        auto& instance = it->second;
        // Jolt returns absolute model-to-world poses, even for nested links.
        // Use the closest animated ancestor exactly once, preserving the full rest transform.
        if (!std::ranges::equal(instance.mNodes, parts, {}, std::identity{}, &Physics::RigidState::mNode))
        {
            instance.mNodes.clear();
            instance.mBindings.clear();
            for (const auto& part : parts)
                instance.mNodes.push_back(part.mNode);
            for (size_t i = 0; i < instance.mShapes.size(); ++i)
            {
                const auto& path = instance.mShapes[i].mPath;
                for (auto node = path.rbegin(); node != path.rend(); ++node)
                {
                    const auto part = std::ranges::find(instance.mNodes, *node);
                    if (part == instance.mNodes.end())
                        continue;
                    instance.mBindings.emplace_back(i, static_cast<size_t>(part - instance.mNodes.begin()));
                    break;
                }
            }
            const auto bound = instance.mBindings.size();
            Log(bound ? Debug::Verbose : Debug::Warning)
                << "VSG placement " << id << " bound " << bound << " shapes to " << parts.size() << " rigid poses";
        }
        for (const auto& [draw, body] : instance.mBindings)
            transformDraw(
                instance, draw, placementMatrix(parts[body].mPose, instance.mScale) * instance.mShapes[draw].mBind);
    }
}
