#include "vsgpages.hpp"
#include "vsgvisibility.hpp"

#include <components/debug/debuglog.hpp>
#include <components/render/hierarchy.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <bit>
#include <cstdlib>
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
            void bind(vsg::CommandBuffer& cmd) const
            {
                const auto& data = _vulkanData[cmd.deviceID];
                vkCmdBindVertexBuffers(cmd.vk(), 0, static_cast<uint32_t>(data.vkBuffers.size()), data.vkBuffers.data(),
                    data.offsets.data());
                vkCmdBindIndexBuffer(cmd.vk(), indices->buffer->vk(cmd.deviceID), indices->offset, indexType);
            }
        };

        struct BlendPlacement final : vsg::Inherit<vsg::Node, BlendPlacement>
        {
            const BlendGeometry* mGeometry;
            const WaterSplit* mWater;
            VsgVisibility* mVisibility;
            uint32_t mFirst, mCount, mInstance, mIndex, mBatch;
            struct Range
            {
                uint32_t mFirst = 0, mCount = 0;
                double mMin = 0, mMax = 0;
            };
            mutable std::array<Range, 2> mRanges;
            vsg::dsphere mBound;
            void accept(vsg::RecordTraversal& visitor) const override
            {
                auto& command = *visitor.getCommandBuffer();
                const auto mask = command.traversalMask;
                const auto view = scenePassIndex(mask);
                const auto range = view < mRanges.size() ? mRanges[view] : Range{};
                if (mWater->mHeight && view == 0)
                {
                    const double lo = range.mCount ? range.mMin : mBound.center.z - mBound.radius;
                    const double hi = range.mCount ? range.mMax : mBound.center.z + mBound.radius;
                    const bool upper = (mask == foregroundMask) == mWater->mAbove;
                    if (upper ? hi < *mWater->mHeight : lo > *mWater->mHeight)
                        return;
                }
                visitor.getState()->record();
                mGeometry->bind(command);
                if (range.mCount)
                    mVisibility->drawOrdered(command, view, range.mFirst, range.mCount);
                else
                    vkCmdDrawIndexed(command.vk(), mCount, 1, mFirst, 0, mInstance);
            }
        };

        // A depth band containing only one binding can be sorted entirely by
        // compute. Mixed bands need the exact global order for other VSG nodes.
        // Only merge adjacent compatible leaves. The representative carries
        // the same pipeline, model-view and descriptor stack as the whole run.
        struct BlendBin final : vsg::Inherit<vsg::Bin, BlendBin>
        {
            mutable std::vector<KeyIndex> mScratch;
            const bool mProfile = std::getenv("NUMIDIUM_VSG_PROFILE") != nullptr;
            mutable uint64_t mEntries = 0, mOrdered = 0, mSaved = 0;
            mutable unsigned mSamples = 0;
            BlendBin()
                : Inherit(transparentBin, NO_SORT)
            {
            }

            void traverse(vsg::RecordTraversal& visitor) const override
            {
                const auto mask = visitor.getCommandBuffer()->traversalMask;
                // The water replay consumes the same ordered ranges as the main view.
                if (mask != foregroundMask)
                    group(scenePassIndex(mask));
                vsg::Bin::traverse(visitor);
            }

            void group(unsigned view) const
            {
                auto& keys = _binElements;
                if (keys.empty())
                    return;
                const auto leaf = [&](size_t i) { return _elements[keys[i].second].child->cast<BlendPlacement>(); };
                // Counting sort the coarse bands in linear time. Clamp the first and
                // last band only for partitioning, retaining exact depths inside each.
                const auto band = [](const KeyIndex& key) {
                    return 255u - static_cast<unsigned>(std::clamp(key.first / 128.f, 0.f, 255.f));
                };
                std::array<size_t, 256> ends{};
                for (const auto& key : keys)
                    ++ends[band(key)];
                size_t offset = 0;
                for (auto& end : ends)
                {
                    const size_t count = end;
                    end = offset;
                    offset += count;
                }
                mScratch.resize(keys.size());
                for (const auto& key : keys)
                    mScratch[ends[band(key)]++] = key;
                keys.swap(mScratch);
                // Tiny indirect runs cost more GPU scheduling than direct draws.
                constexpr size_t minRun = 6;
                size_t write = 0;
                uint32_t cursor = 0;
                size_t begin = 0;
                for (const auto end : ends)
                {
                    if (begin == end)
                        continue;
                    auto* head = leaf(begin);
                    bool uniform = head && end - begin >= minRun && end - begin <= 32;
                    for (size_t i = begin + 1; uniform && i < end; ++i)
                    {
                        const auto* other = leaf(i);
                        uniform = other && other->mGeometry == head->mGeometry;
                    }
                    if (!uniform)
                        std::sort(keys.begin() + begin, keys.begin() + end, [](const auto& a, const auto& b) {
                            return a.first == b.first ? a.second < b.second : a.first > b.first;
                        });
                    while (begin < end)
                    {
                        head = leaf(begin);
                        keys[write++] = keys[begin];
                        if (!head)
                        {
                            ++begin;
                            continue;
                        }
                        auto& range = head->mRanges[view];
                        range = {};
                        std::array<vsg::uivec4, 32> entries;
                        const auto start = begin;
                        range.mMin = head->mBound.center.z;
                        range.mMax = range.mMin;
                        while (begin < end && begin - start < entries.size())
                        {
                            const auto* part = leaf(begin);
                            if (!part || part->mGeometry != head->mGeometry)
                                break;
                            const auto& sphere = part->mBound;
                            range.mMin = std::min(range.mMin, sphere.center.z - sphere.radius);
                            range.mMax = std::max(range.mMax, sphere.center.z + sphere.radius);
                            entries[begin - start] = vsg::uivec4{ part->mIndex, part->mBatch, part->mInstance,
                                std::bit_cast<uint32_t>(keys[begin].first) };
                            ++begin;
                        }
                        const auto count = static_cast<uint32_t>(begin - start);
                        if (count < minRun)
                        {
                            // Restore individual commands, including the per-leaf
                            // water-side test, for short interleaved runs.
                            for (auto i = start + 1; i < begin; ++i)
                            {
                                leaf(i)->mRanges[view] = {};
                                keys[write++] = keys[i];
                            }
                        }
                        else
                        {
                            range.mFirst = cursor;
                            range.mCount = count;
                            head->mVisibility->order(view, cursor, std::span(entries).first(count));
                            cursor += count;
                        }
                    }
                }
                if (mProfile)
                {
                    mEntries += keys.size();
                    mOrdered += cursor;
                    mSaved += keys.size() - write;
                    if (++mSamples == 120)
                    {
                        Log(Debug::Info) << "VSG transparent bin: view=" << view << " entries=" << mEntries
                                         << " ordered=" << mOrdered << " drawsMerged=" << mSaved;
                        mEntries = mOrdered = mSaved = mSamples = 0;
                    }
                }
                keys.resize(write);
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

            void add(VsgVisibility& visibility, uint32_t index, uint32_t page, const vsg::dmat4& matrix,
                const vsg::dsphere& sphere, uint32_t first, uint32_t count)
            {
                auto& region = mRegions[page];
                auto leaf = BlendPlacement::create();
                leaf->mFirst = first;
                leaf->mCount = count;
                leaf->mVisibility = &visibility;
                leaf->mIndex = index;
                leaf->mBatch = visibility.batchIndex();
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

    vsg::ref_ptr<vsg::Bin> makeBlendBin()
    {
        return BlendBin::create();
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
            std::map<uint64_t, uint32_t> pages;
            for (const auto* instance : placements)
            {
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
                    // Camera-facing geometry rotates about its origin. Bound
                    // every orientation, including off-center foliage.
                    if (runs.begin()->second.front()->mFacing)
                        draw->mSphere
                            = vsg::dsphere(vsg::dvec3{}, vsg::length(draw->mSphere.center) + draw->mSphere.radius);
                    // The packed draw spans many meshes, so replace its candidate
                    // triangles for each range before expanding the placements.
                    draw->mFaces.clear();
                    if (runs.begin()->second.front()->mSolid)
                        draw->occluders(*positions, *indices, first, length);
                    for (const auto& [page, instances] : runs)
                    {
                        for (size_t i = 0; i < instances.size();)
                        {
                            const auto n = static_cast<uint32_t>(std::min<size_t>(64, instances.size() - i));
                            mVisibility->pageRun(*draw, page, first, length, n, blended.valid());
                            for (uint32_t j = 0; j < n; ++j)
                            {
                                const auto& transform = instances[i++]->mTransform;
                                const auto index = mVisibility->add(*draw, transform);
                                if (blended)
                                    blended->add(*mVisibility, index, page, transform, draw->mSphere, first, length);
                            }
                        }
                    }
                    base += count;
                    first += length;
                }
                auto state = vsg::StateGroup::create();
                state->add(mPagePipelines[0]);
                state->add(material.second);
                vsg::DataList arrays{ positions, normals, colors, uv };
                draw->assignArrays(arrays);
                draw->assignIndices(indices);
                draw->indexCount = elements;
                // Shadow depth uses coverage, never blend order. Share the same
                // vertex/index arrays and use compacted GPU instances per cascade.
                state->addChild(draw);
                if (blended)
                {
                    blended->finish(arrays, indices);
                    auto color = vsg::StateGroup::create();
                    color->add(mPagePipelines[material.first]);
                    color->add(material.second);
                    color->addChild(blended);
                    root.addChild(color);
                    if (material.first == 2)
                        continue;
                }
                else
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

    void VsgPages::prepare(const AuxiliaryViews& views, unsigned slot)
    {
        mImpl->mWater->mHeight = views.mWaterHeight;
        mImpl->mWater->mAbove = views.mAbove;
        if (mImpl->mVisibility)
            mImpl->mVisibility->prepare(views, slot);
    }

    vsg::ref_ptr<vsg::Group> VsgPages::compute() const
    {
        return mImpl->mCompute;
    }
}
