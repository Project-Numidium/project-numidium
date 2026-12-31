#include "vsgmorph.hpp"

#include <components/debug/debuglog.hpp>
#include <components/render/hierarchy.hpp>
#include <components/sceneutil/workqueue.hpp>
#include <vsg/all.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "morph.comp.hpp"

namespace MWRender
{
    namespace
    {
        using State = std::shared_ptr<const Render::MorphState>;
        constexpr auto storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        const bool trace = std::getenv("NUMIDIUM_MORPH_PROFILE") != nullptr;

        // Match the CPU composer's nearest-neighbour sampling, including lower-resolution age maps.
        std::vector<uint32_t> rgba(const Render::TexturePtr& image, unsigned width, unsigned height, uint32_t fallback)
        {
            std::vector<uint32_t> pixels(size_t(width) * height, fallback);
            if (!image)
                return pixels;
            auto data = Render::unpackRgba(*image);
            if (data.size() < size_t(image->mWidth) * image->mHeight * 4 || data.empty())
                throw std::runtime_error("Missing morph image data");
            for (unsigned y = 0; y < height; ++y)
                for (unsigned x = 0; x < width; ++x)
                {
                    const auto index = (y * image->mHeight / height) * image->mWidth + x * image->mWidth / width;
                    std::memcpy(&pixels[y * width + x], data.data() + 4 * index, 4);
                }
            return pixels;
        }

        struct Image
        {
            unsigned mWidth = 0, mHeight = 0;
            vsg::ref_ptr<vsg::ubvec4Array2D> mData;
            vsg::ref_ptr<vsg::ImageInfo> mInfo;

            void init(const Render::TexturePtr& texture, bool dynamic)
            {
                mWidth = texture->mWidth;
                mHeight = texture->mHeight;
                auto pixels = rgba(texture, mWidth, mHeight, 0);
                mData = vsg::ubvec4Array2D::create(mWidth, mHeight);
                std::memcpy(mData->dataPointer(), pixels.data(), mData->dataSize());
                mData->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
                mData->properties.mipLevels = 1;
                if (dynamic)
                    mData->properties.dataVariance = vsg::DYNAMIC_DATA;
                mInfo = vsg::ImageInfo::create(vsg::Sampler::create(), mData);
            }
        };

        // Private device-local result, copied into the existing draw's vertex streams and sampled image.
        struct Output final : vsg::Inherit<vsg::DescriptorBuffer, Output>
        {
            VkDeviceSize mBytes;
            explicit Output(VkDeviceSize bytes)
                : Inherit(vsg::uintArray::create(1u, 0u), 3, 0, storage)
                , mBytes(bytes)
            {
            }
            void compile(vsg::Context& ctx) override
            {
                auto& info = *bufferInfoList.front();
                if (!info.buffer)
                {
                    auto alignment
                        = ctx.device->getPhysicalDevice()->getProperties().limits.minStorageBufferOffsetAlignment;
                    auto allocation
                        = ctx.deviceMemoryBufferPools->reserveBuffer(mBytes, std::max<VkDeviceSize>(4, alignment),
                            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                            VK_SHARING_MODE_EXCLUSIVE, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                    if (!allocation)
                        throw std::runtime_error("Cannot allocate morph output");
                    info.take(*allocation);
                    info.data = {};
                }
                vsg::DescriptorBuffer::compile(ctx);
            }
        };

        // Word offsets except mOffsets and mStride, which count vec3 elements. See morph.comp.
        struct Parameters
        {
            unsigned mStage = 0, mCount = 0, mShapeModes = 0, mStride = 0, mOffsets = 0, mAdjacency = 0;
            unsigned mWidth = 0, mHeight = 0, mPlaneWidth = 0, mPlaneHeight = 0, mPlanes = 0, mColors = 0,
                     mColorModes = 0;
        };

        struct Dispatch final : vsg::Inherit<vsg::Command, Dispatch>
        {
            Parameters mParams;
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ref_ptr<Output> mOutput;
            vsg::ref_ptr<vsg::BufferInfo> mPositions, mNormals;
            vsg::ref_ptr<vsg::Image> mImage;
            bool mShape = false, mColor = false;

            void record(vsg::CommandBuffer& cmd) const override
            {
                if (!mShape && !mColor)
                    return;
                const auto& output = *mOutput->bufferInfoList.front();
                const auto buffer = output.buffer->vk(cmd.deviceID);
                const auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
                const auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
                const auto barrier
                    = [&](VkPipelineStageFlags src, VkPipelineStageFlags dst, VkAccessFlags from, VkAccessFlags to) {
                          VkMemoryBarrier memory{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                          memory.srcAccessMask = from;
                          memory.dstAccessMask = to;
                          vkCmdPipelineBarrier(cmd, src, dst, 0, 1, &memory, 0, nullptr, 0, nullptr);
                      };
                auto p = mParams;
                const auto run = [&](unsigned stage, unsigned count) {
                    p.mStage = stage;
                    vkCmdPushConstants(cmd, mLayout->vk(cmd.deviceID), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(p), &p);
                    vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
                };
                barrier(transfer | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, compute | transfer,
                    VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT,
                    VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
                if (mShape)
                {
                    run(0, p.mCount);
                    if (mNormals)
                    {
                        barrier(compute, compute, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
                        run(1, p.mCount);
                    }
                }
                if (mColor)
                    run(2, p.mWidth * p.mHeight);
                barrier(compute, transfer, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
                if (mShape)
                {
                    const VkDeviceSize bytes = 12ull * p.mCount;
                    const auto copy = [&](const vsg::BufferInfo& dest, VkDeviceSize offset) {
                        VkBufferCopy region{ output.offset + offset, dest.offset, bytes };
                        vkCmdCopyBuffer(cmd, buffer, dest.buffer->vk(cmd.deviceID), 1, &region);
                    };
                    copy(*mPositions, 0);
                    if (mNormals)
                        copy(*mNormals, bytes);
                    barrier(transfer, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                        VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
                }
                if (mColor)
                {
                    VkImageMemoryBarrier image{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
                    image.srcQueueFamilyIndex = image.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    image.image = mImage->vk(cmd.deviceID);
                    image.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                    image.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    image.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    image.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
                    image.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    vkCmdPipelineBarrier(
                        cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, transfer, 0, 0, nullptr, 0, nullptr, 1, &image);
                    VkBufferImageCopy region{};
                    region.bufferOffset = output.offset + 24ull * p.mCount;
                    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                    region.imageExtent = { p.mWidth, p.mHeight, 1 };
                    vkCmdCopyBufferToImage(cmd, buffer, image.image, image.newLayout, 1, &region);
                    std::swap(image.srcAccessMask, image.dstAccessMask);
                    std::swap(image.oldLayout, image.newLayout);
                    vkCmdPipelineBarrier(
                        cmd, transfer, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &image);
                }
            }
        };

        // Compile and retain bindings with the part, but never bind an idle pipeline.
        struct Batch final : vsg::Inherit<vsg::Commands, Batch>
        {
            vsg::ref_ptr<Dispatch> mSolve;
            void accept(vsg::RecordTraversal& visitor) const override
            {
                if (!mSolve->mShape && !mSolve->mColor)
                    return;
                if (!mSolve->mOutput->bufferInfoList.front()->buffer)
                    throw std::runtime_error("Missing compiled morph output");
                visitor.apply(static_cast<const vsg::Commands&>(*this));
            }
        };

        // No renderer, Lua or VFS access on the worker. A pending request owns its immutable inputs.
        struct Prepare final : SceneUtil::WorkItem
        {
            State mFrom, mTo;
            bool mGpu = false;
            unsigned mWidth = 0, mHeight = 0, mNormalWidth = 0, mNormalHeight = 0;
            std::vector<uint32_t> mOverlay, mPixels, mNormal;
            std::vector<glm::vec3> mVertices, mNormals;
            std::exception_ptr mError;
            void doWork() override
            {
                try
                {
                    const auto& s = *mTo;
                    if (mNormalWidth && s.mNormal != mFrom->mNormal)
                        mNormal = rgba(s.mNormal, mNormalWidth, mNormalHeight, 0xffff8080);
                    if (s.mColor && mGpu && s.mOverlay != mFrom->mOverlay)
                        mOverlay = rgba(s.mOverlay, mWidth, mHeight, 0xff424142);
                    if (s.mColor && !mGpu && (s.mColorWeights != mFrom->mColorWeights || s.mOverlay != mFrom->mOverlay))
                        mPixels
                            = rgba(s.mColor->compose(*s.mBase, s.mColorWeights, s.mOverlay.get()), mWidth, mHeight, 0);
                    if (!s.mColor && s.mBase != mFrom->mBase)
                        mPixels = rgba(s.mBase, mWidth, mHeight, 0);
                    if (!mGpu && s.mShape && (s.mWeights != mFrom->mWeights || s.mAmount != mFrom->mAmount))
                    {
                        auto mesh = *s.mNeutral;
                        Render::applyMorph(mesh.mPositions, s.mShape->evaluate(s.mWeights), 1.f);
                        if (s.mDetailShape)
                            Render::applyMorph(mesh.mPositions, *s.mDetailShape, s.mAmount);
                        if (s.mAdjustNormals)
                        {
                            Render::adjustMorphNormals(mesh, s.mNeutral->mPositions);
                            mNormals = std::move(mesh.mNormals);
                        }
                        mVertices = std::move(mesh.mPositions);
                    }
                }
                catch (...)
                {
                    mError = std::current_exception();
                }
            }
        };
    }

    struct VsgMorph::Impl
    {
        State mCurrent;
        Image mBase, mNormal;
        vsg::ref_ptr<vsg::Data> mPositions, mNormals;
        vsg::ref_ptr<Batch> mCommands;
        vsg::ref_ptr<vsg::floatArray> mGains;
        vsg::ref_ptr<vsg::uintArray> mOverlay;
        std::shared_ptr<Prepare> mPending;

        void init(vsg::VertexIndexDraw& draw)
        {
            const auto& s = *mCurrent;
            auto solve = Dispatch::create();
            auto& p = solve->mParams;
            std::vector<uint32_t> words;
            const auto append = [&](const auto& data) {
                const size_t index = words.size(), bytes = data.size() * sizeof(data[0]);
                words.resize(index + (bytes + 3) / 4);
                if (bytes)
                    std::memcpy(words.data() + index, data.data(), bytes);
                return static_cast<unsigned>(index);
            };
            static_assert(sizeof(glm::vec3) == 12);
            if (s.mShape)
            {
                auto& mesh = *s.mNeutral;
                p.mCount = static_cast<unsigned>(mesh.mPositions.size());
                p.mStride = s.mShape->mCount;
                p.mShapeModes = static_cast<unsigned>(s.mShape->mScale.size());
                append(mesh.mPositions);
                if (mesh.mNormals.size() == p.mCount)
                    append(mesh.mNormals);
                else
                    words.resize(6 * p.mCount);
                if (s.mDetailShape)
                    append(*s.mDetailShape);
                else
                    words.resize(9 * p.mCount);
                p.mOffsets = append(s.mShape->mOffsets) / 3;
                solve->mPositions = draw.arrays[0];
                if (s.mAdjustNormals && mesh.mNormals.size() == p.mCount)
                {
                    solve->mNormals = draw.arrays[1];
                    std::vector<std::vector<unsigned>> adjacent(p.mCount);
                    for (size_t i = 2; i < mesh.mIndices.size(); i += 3)
                    {
                        const auto a = mesh.mIndices[i - 2], b = mesh.mIndices[i - 1], c = mesh.mIndices[i];
                        if (std::max({ a, b, c }) < p.mCount)
                        {
                            adjacent[a].insert(adjacent[a].end(), { b, c });
                            adjacent[b].insert(adjacent[b].end(), { c, a });
                            adjacent[c].insert(adjacent[c].end(), { a, b });
                        }
                    }
                    p.mAdjacency = static_cast<unsigned>(words.size());
                    words.resize(words.size() + p.mCount + 1);
                    for (unsigned i = 0; i < p.mCount; ++i)
                    {
                        const auto start = append(adjacent[i]);
                        words[p.mAdjacency + i] = start;
                    }
                    words[p.mAdjacency + p.mCount] = static_cast<unsigned>(words.size());
                }
            }
            if (s.mColor)
            {
                p.mWidth = mBase.mWidth;
                p.mHeight = mBase.mHeight;
                p.mPlaneWidth = s.mColor->mWidth;
                p.mPlaneHeight = s.mColor->mHeight;
                p.mColorModes = static_cast<unsigned>(s.mColor->mScale.size());
                p.mPlanes = append(s.mColor->mPlanes);
                p.mColors = append(rgba(s.mBase, p.mWidth, p.mHeight, 0));
                solve->mImage = mBase.mInfo->imageView->image;
                auto overlay = rgba(s.mOverlay, p.mWidth, p.mHeight, 0xff424142);
                mOverlay = vsg::uintArray::create(p.mWidth * p.mHeight);
                std::memcpy(mOverlay->dataPointer(), overlay.data(), mOverlay->dataSize());
                mOverlay->properties.dataVariance = vsg::DYNAMIC_DATA;
            }
            else
                mOverlay = vsg::uintArray::create(1u, 0u);

            auto source = vsg::uintArray::create(static_cast<unsigned>(words.size()));
            // Register newly attached basis buffers with the viewer's transfer task.
            // They are uploaded once and never dirtied by slider edits.
            source->properties.dataVariance = vsg::DYNAMIC_DATA;
            std::memcpy(source->dataPointer(), words.data(), source->dataSize());
            mGains = vsg::floatArray::create(p.mShapeModes + 1 + p.mColorModes, 0.f);
            mGains->properties.dataVariance = vsg::DYNAMIC_DATA;
            solve->mOutput = Output::create(24ull * p.mCount + 4ull * p.mWidth * p.mHeight);
            vsg::DescriptorSetLayoutBindings bindings;
            for (unsigned i = 0; i < 4; ++i)
                bindings.push_back({ i, storage, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr });
            auto layout
                = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Parameters) } });
            auto stage = vsg::ShaderStage::create(VK_SHADER_STAGE_COMPUTE_BIT, "main",
                vsg::ShaderModule::SPIRV(std::begin(morph_comp), std::end(morph_comp)));
            mCommands = Batch::create();
            mCommands->addChild(vsg::BindComputePipeline::create(vsg::ComputePipeline::create(layout, stage)));
            mCommands->addChild(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_COMPUTE, layout.get(), 0,
                vsg::Descriptors{ vsg::DescriptorBuffer::create(source, 0, 0, storage),
                    vsg::DescriptorBuffer::create(mGains, 1, 0, storage),
                    vsg::DescriptorBuffer::create(mOverlay, 2, 0, storage), solve->mOutput }));
            solve->mLayout = layout;
            mCommands->addChild(solve);
            mCommands->mSolve = solve;
        }

        void apply(const State& state)
        {
            if (mCommands)
            {
                const auto& s = *state;
                mCommands->mSolve->mShape
                    |= s.mShape && (s.mWeights != mCurrent->mWeights || s.mAmount != mCurrent->mAmount);
                mCommands->mSolve->mColor
                    |= s.mColor && (s.mColorWeights != mCurrent->mColorWeights || s.mOverlay != mCurrent->mOverlay);
                unsigned index = 0;
                const auto set = [&](const auto& basis, const auto& weights) {
                    if (!basis || basis->mScale.size() != weights.size())
                        throw std::runtime_error("Invalid morph coefficients");
                    for (size_t i = 0; i < weights.size(); ++i)
                    {
                        const float value = weights[i] * basis->mScale[i];
                        if (!std::isfinite(value))
                            throw std::runtime_error("Nonfinite morph weight");
                        (*mGains)[index++] = value;
                    }
                };
                if (s.mShape)
                    set(s.mShape, s.mWeights);
                (*mGains)[index++] = s.mAmount;
                if (s.mColor)
                    set(s.mColor, s.mColorWeights);
                mGains->dirty();
            }
            mCurrent = state;
        }
    };

    VsgMorph::VsgMorph(State state, vsg::VertexIndexDraw& draw, const Render::TexturePtr& base, bool compute)
        : mImpl(std::make_unique<Impl>())
    {
        auto& impl = *mImpl;
        impl.mCurrent = state;
        const auto& s = *state;
        // Bound storage ranges and dispatch sizes to Vulkan's guaranteed minimum limits.
        const bool gpu = compute && (s.mShape || s.mColor) && (!s.mShape || s.mShape->mOffsets.size() < 3000000)
            && (!s.mAdjustNormals || s.mNeutral->mIndices.size() < 1000000)
            && (!s.mColor || size_t(base->mWidth) * base->mHeight <= (65535u * 64u));
        if (s.mBase)
            impl.mBase.init(base, !gpu || !s.mColor);
        if (s.mNormal)
            impl.mNormal.init(s.mNormal, true);
        if (gpu)
            impl.init(draw);
        else if (s.mShape)
        {
            impl.mPositions = draw.arrays[0]->data;
            impl.mNormals = draw.arrays[1]->data;
            impl.mPositions->properties.dataVariance = vsg::DYNAMIC_DATA;
            impl.mNormals->properties.dataVariance = vsg::DYNAMIC_DATA;
        }
        if (trace && (s.mShape || s.mColor))
            Log(Debug::Verbose) << "Morph backend " << (gpu ? "compute" : "worker");
    }

    VsgMorph::~VsgMorph() = default;
    vsg::ref_ptr<vsg::ImageInfo> VsgMorph::base() const
    {
        return mImpl->mBase.mInfo;
    }
    vsg::ref_ptr<vsg::ImageInfo> VsgMorph::normal() const
    {
        return mImpl->mNormal.mInfo;
    }
    vsg::ref_ptr<vsg::Node> VsgMorph::commands() const
    {
        return mImpl->mCommands;
    }

    void VsgMorph::update(const State& state, SceneUtil::WorkQueue& queue)
    {
        auto& impl = *mImpl;
        auto& job = impl.mPending;
        const auto& current = impl.mCurrent;
        if (impl.mCommands)
            impl.mCommands->mSolve->mShape = impl.mCommands->mSolve->mColor = false;
        // One in-flight snapshot per part. The scene holds the latest requested state.
        // Dropping a part never waits for its worker or publishes into another actor.
        if (job)
        {
            if (!job->isDone())
                return;
            auto ready = std::exchange(job, {});
            if (ready->mError)
            {
                try
                {
                    std::rethrow_exception(ready->mError);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Warning) << "Morph preparation failed: " << e.what();
                }
                impl.mCurrent = ready->mTo;
                return;
            }
            if (state == current)
                return;
            const auto copy = [](const auto& data, const auto& values) {
                if (values.empty())
                    return;
                if (!data || data->dataSize() != values.size() * sizeof(values[0]))
                    throw std::runtime_error("Mismatched editable stream size");
                std::memcpy(data->dataPointer(), values.data(), data->dataSize());
                data->dirty();
            };
            copy(impl.mPositions, ready->mVertices);
            copy(impl.mNormals, ready->mNormals);
            copy(impl.mBase.mData, ready->mPixels);
            copy(impl.mNormal.mData, ready->mNormal);
            copy(impl.mOverlay, ready->mOverlay);
            // A newer slider sample may already use exactly the image inputs we just prepared.
            const bool reuse = impl.mCommands && state->mOverlay == ready->mTo->mOverlay
                && state->mBase == ready->mTo->mBase && state->mNormal == ready->mTo->mNormal;
            impl.apply(reuse ? state : ready->mTo);
            if (state == current)
                return;
        }
        if (current == state)
            return;
        if (impl.mCommands && state->mOverlay == current->mOverlay && state->mBase == current->mBase
            && state->mNormal == current->mNormal)
        {
            impl.apply(state);
            return;
        }
        job = std::make_shared<Prepare>();
        job->mFrom = current;
        job->mTo = state;
        job->mGpu = bool(impl.mCommands);
        job->mWidth = impl.mBase.mWidth;
        job->mHeight = impl.mBase.mHeight;
        job->mNormalWidth = impl.mNormal.mWidth;
        job->mNormalHeight = impl.mNormal.mHeight;
        queue.addWorkItem(job);
    }
}
