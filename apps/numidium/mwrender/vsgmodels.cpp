#include "vsgmodels.hpp"

#include "vsgtextures.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/nif/extra.hpp>
#include <components/nif/node.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/resource/niffilemanager.hpp>

#include <vsg/all.h>

#include <cstring>
#include <set>

#include "interior.frag.hpp"
#include "interior.vert.hpp"

namespace MWRender
{
    namespace
    {
        template <class Matrix>
        vsg::dmat4 transform(const Matrix& matrix)
        {
            // OSG row vectors become VSG column vectors.
            vsg::dmat4 result;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    result[i][j] = matrix(i, j);
            return result;
        }

        struct Properties
        {
            bool mLegacy = false;
            bool mMarkers = false;
            bool mSpecular = true;
            const Nif::NiVertexColorProperty* mVertexColor = nullptr;

            explicit Properties(const Nif::NIFFile& file, const Nif::NiAVObject& root)
                : mLegacy(file.mVersion <= Nif::NIFFile::NIFVersion::VER_MW)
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

        vsg::ref_ptr<vsg::ushortArray> triangles(const Render::MeshView& mesh)
        {
            std::vector<uint16_t> indices;
            for (const auto& primitive : mesh.mPrimitives)
            {
                if (primitive.mTopology == Render::Topology::Lines)
                    continue;
                const auto src = primitive.mIndices;
                const bool strip = primitive.mTopology == Render::Topology::TriangleStrip;
                for (size_t i = 2; i < src.size(); i += strip ? 1 : 3)
                {
                    auto a = src[i - 2], b = src[i - 1], c = src[i];
                    if (a == b || b == c || a == c || std::max({ a, b, c }) >= mesh.mPositions.size())
                        continue;
                    if (strip && i % 2)
                        std::swap(a, b);
                    indices.insert(indices.end(), { a, b, c });
                }
            }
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
            VsgTextures mTextures;
            std::string_view mNormalSuffix;
            vsg::ref_ptr<vsg::DescriptorBuffer> mLights;
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ShaderStages mStages;
            using Key = std::tuple<int, int, bool, bool, Nif::NiStencilProperty::DrawMode>;
            std::map<Key, vsg::ref_ptr<vsg::BindGraphicsPipeline>> mPipelines;
            std::set<const Nif::NiAVObject*> mParents;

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
                auto raster = vsg::RasterizationState::create();
                if (props.mFaces == Nif::NiStencilProperty::DrawMode::Both)
                    raster->cullMode = VK_CULL_MODE_NONE;
                if (props.mFaces == Nif::NiStencilProperty::DrawMode::Clockwise)
                    raster->frontFace = VK_FRONT_FACE_CLOCKWISE;
                auto blend = vsg::ColorBlendState::create();
                if (props.blended())
                {
                    blend->configureAttachments(true);
                    auto& attachment = blend->attachments.front();
                    attachment.srcColorBlendFactor = blendFactor(src);
                    attachment.dstColorBlendFactor = blendFactor(dst);
                }
                auto depth = vsg::DepthStencilState::create();
                depth->depthTestEnable = test;
                depth->depthWriteEnable = write;
                auto states = vsg::GraphicsPipelineStates{ input, vsg::InputAssemblyState::create(), raster,
                    vsg::MultisampleState::create(), blend, depth };
                result = vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(mLayout, mStages, states));
                return result;
            }

            vsg::ref_ptr<vsg::Node> geometry(const Render::MeshView& mesh, const Properties& props)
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
                auto draw = vsg::VertexIndexDraw::create();
                draw->assignArrays(vsg::DataList{ positions, attribute<vsg::vec3Array>(mesh.mNormals, count),
                    attribute<vsg::vec4Array>(mesh.mColors, count, vsg::vec4(1, 1, 1, 1)), coords,
                    glow ? uv(glow) : coords });
                draw->assignIndices(indices);
                draw->indexCount = static_cast<uint32_t>(indices->size());
                draw->instanceCount = 1;

                auto diffuse = mTextures.texture(base ? &*base : nullptr, false);
                auto normal = mTextures.normal(base ? &*base : nullptr, mNormalSuffix);
                auto emission = mTextures.texture(glow ? &*glow : nullptr, true);
                auto values = vsg::vec4Array::create(5U);
                auto& data = *values;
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
                if (props.mVertexColor && mode == Mode::VertMode_SrcAmbDif
                    && props.mVertexColor->mLightingMode == Nif::NiVertexColorProperty::LightMode::LightMode_Emissive)
                {
                    mode = Mode::VertMode_SrcIgnore;
                    data[0] = vsg::vec4(0, 0, 0, data[0].w);
                    data[1] = vsg::vec4();
                }
                data[4].w = mesh.mColors.size() == count ? static_cast<float>(mode) : 0.f;
                vsg::Descriptors descriptors{ mLights, vsg::DescriptorBuffer::create(values, 1),
                    vsg::DescriptorImage::create(diffuse, 2),
                    vsg::DescriptorImage::create(normal ? normal : mTextures.texture(nullptr, false), 3),
                    vsg::DescriptorImage::create(emission, 4) };
                auto state = vsg::StateGroup::create();
                state->add(pipeline(props));
                state->add(
                    vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, mLayout.get(), 0, descriptors));
                state->addChild(draw);
                mTriangles += draw->indexCount / 3;
                if (props.blended() && !props.mAlpha->noSorter())
                {
                    vsg::dbox box;
                    for (const auto& position : *positions)
                        box.add(vsg::dvec3(position));
                    const auto center = (box.min + box.max) * 0.5;
                    return vsg::DepthSorted::create(10, vsg::dsphere(center, vsg::length(box.max - center)), state);
                }
                return state;
            }

        public:
            size_t mTriangles = 0;

            Builder(const VFS::Manager& vfs, std::string_view normalSuffix, vsg::ref_ptr<vsg::vec4Array> lights)
                : mTextures(vfs)
                , mNormalSuffix(normalSuffix)
                , mLights(vsg::DescriptorBuffer::create(lights, 0))
            {
                vsg::DescriptorSetLayoutBindings bindings;
                for (uint32_t i = 0; i < 5; ++i)
                    bindings.push_back(
                        { i, i < 2 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                            VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
                mLayout = vsg::PipelineLayout::create(
                    vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
                mStages = { vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                vsg::ShaderModule::SPIRV(std::begin(interior_vert), std::end(interior_vert))),
                    vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                        vsg::ShaderModule::SPIRV(std::begin(interior_frag), std::end(interior_frag))) };
            }

            size_t textures() const { return mTextures.size(); }

            void append(vsg::Group& parent, const Nif::NiAVObject& node, Properties props)
            {
                if (node.isHidden() || node.mRecordType == Nif::RC_RootCollisionNode || !mParents.insert(&node).second)
                    return;
                props.inherit(node);
                auto local = vsg::MatrixTransform::create(transform(node.mTransform.toMatrix()));
                if (const auto* shape = dynamic_cast<const Nif::NiGeometry*>(&node);
                    shape && !props.skipGeometry(shape->mName))
                {
                    if (auto draw = geometry(Nif::describeMesh(*shape), props))
                        local->addChild(draw);
                }
                if (const auto* group = dynamic_cast<const Nif::NiNode*>(&node))
                {
                    const auto* selection = dynamic_cast<const Nif::NiSwitchNode*>(group);
                    for (size_t i = 0; i < group->mChildren.size(); ++i)
                    {
                        const auto& child = group->mChildren[i];
                        if (!child.empty() && (!selection || i == selection->mInitialIndex))
                            append(*local, *child.getPtr(), props);
                    }
                }
                if (!local->children.empty())
                    parent.addChild(local);
                mParents.erase(&node);
            }
        };
    }

    vsg::ref_ptr<vsg::Group> buildVsgModels(const VFS::Manager& vfs, Resource::NifFileManager& files,
        std::span<const EsmLoader::Placement> placements, std::string_view normalSuffix,
        vsg::ref_ptr<vsg::vec4Array> lights)
    {
        Builder builder(vfs, normalSuffix, lights);
        auto root = vsg::Group::create();
        std::map<VFS::Path::Normalized, vsg::ref_ptr<vsg::Group>> models;
        for (const auto& placement : placements)
        {
            const auto path = Misc::ResourceHelpers::correctMeshPath(placement.mModel);
            auto& model = models[path];
            if (!model)
            {
                model = vsg::Group::create();
                auto file = files.get(path);
                for (const auto* object : file->mRoots)
                    if (const auto* node = dynamic_cast<const Nif::NiAVObject*>(object))
                        builder.append(*model, *node, Properties(*file, *node));
            }
            if (model->children.empty())
                continue;
            const auto scale = placement.mScale;
            const auto& pos = placement.mPosition;
            auto instance = vsg::MatrixTransform::create(transform(osg::Matrix::scale(scale, scale, scale)
                * osg::Matrix::rotate(Misc::Convert::makeOsgQuat(pos)) * osg::Matrix::translate(pos.asVec3())));
            instance->addChild(model);
            root->addChild(instance);
        }
        Log(Debug::Info) << "VSG scene: " << root->children.size() << " instances, " << models.size() << " models, "
                         << builder.mTriangles << " unique triangles, " << builder.textures() << " textures";
        if (root->children.empty())
            throw std::runtime_error("No visible interior geometry");
        return root;
    }
}
