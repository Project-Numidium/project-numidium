#include "vsgpages.hpp"
#include "vsgvisibility.hpp"

#include <components/render/hierarchy.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <cstring>
#include <map>

#include "interior.frag.hpp"
#include "paged_actor.vert.hpp"

namespace MWRender
{
    namespace
    {
        struct WaterSplit
        {
            std::optional<float> mHeight;
            bool mAbove = false;
        };

        // A blended range cannot be submitted in material order. Retain a single
        // vertex/index allocation per material and let VSG interleave individual
        // placements with particles, hair and other transparent geometry.
        struct BlendGeometry final : vsg::Inherit<vsg::VertexIndexDraw, BlendGeometry>
        {
            void draw(vsg::CommandBuffer& cmd, uint32_t first, uint32_t count, uint32_t instance) const
            {
                const auto& data = _vulkanData[cmd.deviceID];
                vkCmdBindVertexBuffers(cmd.vk(), 0, static_cast<uint32_t>(data.vkBuffers.size()), data.vkBuffers.data(),
                    data.offsets.data());
                vkCmdBindIndexBuffer(cmd.vk(), indices->buffer->vk(cmd.deviceID), indices->offset, indexType);
                vkCmdDrawIndexed(cmd.vk(), count, 1, first, 0, instance);
            }
        };

        struct BlendPlacement final : vsg::Inherit<vsg::Node, BlendPlacement>
        {
            const BlendGeometry* mGeometry;
            const WaterSplit* mWater;
            uint32_t mFirst, mCount, mInstance;
            vsg::dsphere mBound;
            void accept(vsg::RecordTraversal& visitor) const override
            {
                auto& command = *visitor.getCommandBuffer();
                const auto mask = command.traversalMask;
                if (mWater->mHeight && (mask == foregroundMask || mask == sceneMask(ScenePass::Main)))
                {
                    const double side = (mBound.center.z - *mWater->mHeight) * (mWater->mAbove ? 1. : -1.);
                    if (mask == foregroundMask ? side < -mBound.radius : side > mBound.radius)
                        return;
                }
                visitor.getState()->record();
                mGeometry->draw(command, mFirst, mCount, mInstance);
            }
        };

        struct BlendPages final : vsg::Inherit<vsg::Group, BlendPages>
        {
            struct Region
            {
                vsg::dbox mBox;
                vsg::dsphere mBound;
                std::vector<vsg::ref_ptr<BlendPlacement>> mLeaves;
            };
            std::map<uint32_t, Region> mRegions;
            vsg::ref_ptr<BlendGeometry> mGeometry = BlendGeometry::create();
            std::shared_ptr<WaterSplit> mWater;
            std::vector<vsg::mat4> mMatrices;

            void add(
                uint32_t page, const vsg::dmat4& matrix, const vsg::dsphere& sphere, uint32_t first, uint32_t count)
            {
                auto& region = mRegions[page];
                auto leaf = BlendPlacement::create();
                leaf->mFirst = first;
                leaf->mCount = count;
                leaf->mGeometry = mGeometry.get();
                leaf->mWater = mWater.get();
                leaf->mInstance = static_cast<uint32_t>(mMatrices.size());
                mMatrices.emplace_back(matrix);
                leaf->mBound = worldBound(sphere, matrix);
                const auto& bound = leaf->mBound;
                const vsg::dvec3 radius(bound.radius, bound.radius, bound.radius);
                region.mBox.add(bound.center - radius);
                region.mBox.add(bound.center + radius);
                region.mLeaves.push_back(leaf);
            }
            void finish(vsg::DataList arrays, vsg::ref_ptr<vsg::uintArray> indices)
            {
                for (auto& [page, region] : mRegions)
                {
                    auto center = (region.mBox.min + region.mBox.max) * .5;
                    region.mBound = vsg::dsphere(center, vsg::length(region.mBox.max - center));
                }
                auto transforms = vsg::mat4Array::create(static_cast<uint32_t>(mMatrices.size()));
                std::copy(mMatrices.begin(), mMatrices.end(), transforms->begin());
                std::vector<vsg::mat4>().swap(mMatrices);
                arrays.push_back(transforms);
                mGeometry->assignArrays(arrays);
                mGeometry->assignIndices(indices);
                // Declare the bin and shared allocation to compilation and resource visitors.
                addChild(vsg::DepthSorted::create(transparentBin, vsg::dsphere{}, mGeometry));
            }
            void traverse(vsg::RecordTraversal& visitor) const override
            {
                const auto& state = *visitor.getState();
                const auto& mv = state.modelviewMatrixStack.top();
                for (const auto& [page, region] : mRegions)
                {
                    if (!state.intersect(region.mBound))
                        continue;
                    for (const auto& leaf : region.mLeaves)
                    {
                        if (!state.intersect(leaf->mBound))
                            continue;
                        const auto& c = leaf->mBound.center;
                        const auto depth = -(mv[0][2] * c.x + mv[1][2] * c.y + mv[2][2] * c.z + mv[3][2]);
                        visitor.addToBin(transparentBin, depth, leaf.get());
                    }
                }
            }
        };

    }

    struct VsgPages::Impl
    {
        vsg::ref_ptr<vsg::Camera> mCamera;
        vsg::ref_ptr<vsg::Group> mCompute = vsg::Group::create();
        vsg::ref_ptr<VsgVisibility> mVisibility;
        std::array<vsg::ref_ptr<vsg::BindGraphicsPipeline>, 3> mPagePipelines;
        std::shared_ptr<WaterSplit> mWater = std::make_shared<WaterSplit>();
        Impl(vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::PipelineLayout> layout)
        {
            mCamera = camera;
            vsg::ShaderStages stages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                          vsg::ShaderModule::SPIRV(
                                              std::begin(paged_actor_vert), std::end(paged_actor_vert))),
                vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                    vsg::ShaderModule::SPIRV(std::begin(interior_frag), std::end(interior_frag))) };
            addShadowStage(stages);
            auto input = vsg::VertexInputState::create();
            constexpr VkFormat formats[]{ VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT,
                VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32_SFLOAT };
            constexpr uint32_t strides[]{ 12, 12, 16, 8 };
            for (uint32_t i = 0; i < std::size(formats); ++i)
            {
                input->vertexBindingDescriptions.push_back({ i, strides[i], VK_VERTEX_INPUT_RATE_VERTEX });
                input->vertexAttributeDescriptions.push_back({ i, i, formats[i], 0 });
            }
            for (unsigned mode = 0; mode < 3; ++mode)
            {
                auto attributes = vsg::VertexInputState::create();
                attributes->vertexBindingDescriptions = input->vertexBindingDescriptions;
                attributes->vertexAttributeDescriptions = input->vertexAttributeDescriptions;
                const uint32_t slot = mode ? 4u : 5u;
                attributes->vertexBindingDescriptions.push_back({ slot, 64, VK_VERTEX_INPUT_RATE_INSTANCE });
                for (uint32_t i = 0; i < 4; ++i)
                    attributes->vertexAttributeDescriptions.push_back(
                        { 5 + i, slot, VK_FORMAT_R32G32B32A32_SFLOAT, 16 * i });
                auto raster = vsg::RasterizationState::create();
                raster->cullMode = VK_CULL_MODE_NONE;
                auto blend = vsg::ColorBlendState::create();
                blend->configureAttachments(mode != 0);
                if (mode == 2)
                    blend->attachments.front().dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                auto depth = vsg::DepthStencilState::create();
                depth->depthWriteEnable = !mode;
                mPagePipelines[mode] = vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(layout, stages,
                    vsg::GraphicsPipelineStates{ attributes, vsg::InputAssemblyState::create(), raster,
                        vsg::MultisampleState::create(), blend, depth }));
            }
        }

        // Share a geometry range across all placements of the same mesh. A material
        // binds once for all its pages. Split long runs to bound work per compute lane.
        void build(std::span<const PageInstance* const> placements, vsg::Group& root, vsg::Group& casters)
        {
            using Runs = std::map<uint32_t, std::vector<const PageInstance*>>;
            using Meshes = std::map<const Render::Mesh*, Runs>;
            std::map<std::pair<unsigned, vsg::ref_ptr<vsg::StateCommand>>, Meshes> materials;
            std::map<uint64_t, uint32_t> opaquePages, blendedPages;
            for (const auto* instance : placements)
            {
                // Only opaque page indices address the GPU bounds buffer. Keep them dense.
                auto& pages = instance->mBlend ? blendedPages : opaquePages;
                const auto page
                    = pages.try_emplace(instance->mRegion, static_cast<uint32_t>(pages.size())).first->second;
                materials[{ instance->mBlend, instance->mBinding }][instance->mGeometry.get()][page].push_back(
                    instance);
            }
            mCompute->children.clear();
            mVisibility = VsgVisibility::create(mCamera, mVisibility.get());
            mCompute->addChild(mVisibility);
            for (const auto& [material, meshes] : materials)
            {
                uint32_t vertices = 0, elements = 0;
                for (const auto& [mesh, runs] : meshes)
                {
                    vertices += static_cast<uint32_t>(mesh->mPositions.size());
                    elements += static_cast<uint32_t>(mesh->mIndices.size());
                }
                auto positions = vsg::vec3Array::create(vertices);
                auto normals = vsg::vec3Array::create(vertices, vsg::vec3{});
                auto colors = vsg::vec4Array::create(vertices, vsg::vec4(1, 1, 1, 1));
                auto uv = vsg::vec2Array::create(vertices, vsg::vec2{});
                auto indices = vsg::uintArray::create(elements);
                auto draw = IndirectMesh::create();
                auto blended = material.first ? BlendPages::create() : nullptr;
                if (blended)
                    blended->mWater = mWater;
                uint32_t base = 0, first = 0;
                for (const auto& [mesh, runs] : meshes)
                {
                    const auto count = static_cast<uint32_t>(mesh->mPositions.size());
                    const auto length = static_cast<uint32_t>(mesh->mIndices.size());
                    const auto copy = [&](const auto& source, auto& target) {
                        static_assert(sizeof(source.front()) == sizeof((*target)[0]));
                        if (source.size() == count)
                            std::memcpy(&(*target)[base], source.data(), count * sizeof(source.front()));
                    };
                    copy(mesh->mPositions, positions);
                    copy(mesh->mNormals, normals);
                    copy(mesh->mColors, colors);
                    copy(mesh->mUV, uv);
                    std::transform(mesh->mIndices.begin(), mesh->mIndices.end(), &(*indices)[first],
                        [base](unsigned i) { return base + i; });
                    const auto& c = mesh->mBounds.mCenter;
                    draw->mSphere = vsg::dsphere(c.x, c.y, c.z, mesh->mBounds.mRadius);
                    for (const auto& [page, instances] : runs)
                    {
                        if (blended)
                        {
                            for (const auto* instance : instances)
                                blended->add(page, instance->mTransform, draw->mSphere, first, length);
                            continue;
                        }
                        for (size_t i = 0; i < instances.size();)
                        {
                            const auto n = static_cast<uint32_t>(std::min<size_t>(64, instances.size() - i));
                            mVisibility->pageRun(*draw, page, first, length, n);
                            for (uint32_t j = 0; j < n; ++j)
                                mVisibility->add(*draw, instances[i++]->mTransform);
                        }
                    }
                    base += count;
                    first += length;
                }
                auto state = vsg::StateGroup::create();
                state->add(mPagePipelines[material.first]);
                state->add(material.second);
                vsg::DataList arrays{ positions, normals, colors, uv };
                if (blended)
                {
                    blended->finish(arrays, indices);
                    state->addChild(blended);
                }
                else
                {
                    draw->assignArrays(arrays);
                    draw->assignIndices(indices);
                    draw->indexCount = elements;
                    state->addChild(draw);
                }
                root.addChild(state);
                casters.addChild(state);
            }
        }
    };

    VsgPages::VsgPages(vsg::ref_ptr<vsg::Camera> camera, vsg::ref_ptr<vsg::PipelineLayout> layout)
        : mImpl(std::make_unique<Impl>(camera, layout))
    {
    }

    VsgPages::~VsgPages() = default;

    void VsgPages::build(std::span<const PageInstance* const> placements, vsg::Group& root, vsg::Group& casters)
    {
        mImpl->build(placements, root, casters);
    }

    void VsgPages::prepare(const AuxiliaryViews& views)
    {
        mImpl->mWater->mHeight = views.mWaterHeight;
        mImpl->mWater->mAbove = views.mAbove;
        if (mImpl->mVisibility)
            mImpl->mVisibility->prepare(views);
    }

    vsg::ref_ptr<vsg::Group> VsgPages::compute() const
    {
        return mImpl->mCompute;
    }
}
