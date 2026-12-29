#include "vsgvisibility.hpp"

#include <components/debug/debuglog.hpp>

#include <vsg/state/DescriptorBuffer.h>
#include <vsg/state/ShaderStage.h>
#include <vsg/vk/Context.h>
#include <vsg/vk/DeviceMemory.h>

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "paged_visibility.comp.hpp"
#include "visibility.comp.hpp"

namespace MWRender
{
    namespace
    {
        // See visibility.comp for the level offsets. Keep the triangle tail aligned to vec4.
        constexpr VkDeviceSize counterOffset = 10880 * sizeof(uint32_t);
        constexpr VkDeviceSize hierarchyBytes = counterOffset + sizeof(vsg::uivec4);

        void upload(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, const void* src, size_t bytes)
        {
            auto* data = static_cast<const std::byte*>(src);
            while (bytes)
            {
                // Vulkan limits each inline update to 64 KiB.
                const auto length = std::min<size_t>(bytes, 65536);
                vkCmdUpdateBuffer(cmd, buffer, offset, length, data);
                data += length;
                bytes -= length;
                offset += length;
            }
        }

        // Compare only immutable inputs, never GPU-written visibility flags or counters.
        template <class T>
        size_t uploadChanges(VkCommandBuffer cmd, VkBuffer buffer, VkDeviceSize offset, const std::vector<T>& data,
            const std::vector<T>* previous)
        {
            const auto bytes = std::as_bytes(std::span(data));
            const auto old = previous ? std::as_bytes(std::span(*previous)) : std::span<const std::byte>{};
            // Coalesce adjacent changes so even a fully replaced page uses
            // the maximum inline transfer size.
            size_t first = 0, skipped = 0;
            for (size_t start = 0; start < bytes.size() && start < old.size(); start += 4096)
            {
                const size_t size = std::min<size_t>(4096, bytes.size() - start);
                if (start + size <= old.size() && std::memcmp(old.data() + start, bytes.data() + start, size) == 0)
                {
                    upload(cmd, buffer, offset + first, bytes.data() + first, start - first);
                    first = start + size;
                    skipped += size;
                }
            }
            if (first < bytes.size())
                upload(cmd, buffer, offset + first, bytes.data() + first, bytes.size() - first);
            return bytes.size() - skipped;
        }

        void barrier(VkCommandBuffer cmd, VkPipelineStageFlags from, VkAccessFlags writes, VkPipelineStageFlags to,
            VkAccessFlags reads)
        {
            VkMemoryBarrier memory{};
            memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
            memory.srcAccessMask = writes;
            memory.dstAccessMask = reads;
            vkCmdPipelineBarrier(cmd, from, to, 0, 1, &memory, 0, nullptr, 0, nullptr);
        }

        template <class Elements>
        void collectFaces(std::vector<IndirectMesh::Face>& faces, const vsg::vec3Array& vertices,
            const Elements& elements, size_t first, size_t length, float winding, size_t limit, float minArea)
        {
            for (size_t i = first; i + 2 < first + length && faces.size() < limit; i += 3)
            {
                const auto& a = vertices[elements[i]];
                const auto& b = vertices[elements[i + 1]];
                const auto& c = vertices[elements[i + 2]];
                if (vsg::length(vsg::cross(b - a, c - a)) > minArea)
                    faces.push_back({ vsg::vec4(a, 0), vsg::vec4(b, winding), vsg::vec4(c, 0) });
            }
        }
    }

    void IndirectMesh::occluders(const vsg::vec3Array& vertices, const vsg::ushortArray& elements, float winding)
    {
        collectFaces(mFaces, vertices, elements, 0, elements.size(), winding, 32, 8192.f);
    }

    void IndirectMesh::occluders(
        const vsg::vec3Array& vertices, const vsg::uintArray& elements, uint32_t first, uint32_t length)
    {
        // Paged pipelines draw both sides. Favor broad faces so distant
        // detail and repeated props cannot exhaust the raster budget.
        collectFaces(mFaces, vertices, elements, first, length, 0.f, 16, 16384.f);
    }

    void IndirectMesh::record(vsg::CommandBuffer& command) const
    {
        const auto& data = _vulkanData[command.deviceID];
        const auto cmd = command.vk();
        vkCmdBindVertexBuffers(
            cmd, 0, static_cast<uint32_t>(data.vkBuffers.size()), data.vkBuffers.data(), data.offsets.data());
        const auto instances = mTransforms->vk(command.deviceID);
        const auto pass = scenePassIndex(command.traversalMask);
        const auto offset = mTransformOffset + pass * mTransformStride;
        vkCmdBindVertexBuffers(cmd, 5, 1, &instances, &offset);
        vkCmdBindIndexBuffer(cmd, indices->buffer->vk(command.deviceID), indices->offset, indexType);
        constexpr auto stride = sizeof(VkDrawIndexedIndirectCommand);
        if (mDrawCompact)
        {
            const auto buffer = mCommands->vk(command.deviceID);
            const auto first = mCommandOffset + pass * mCommandStride;
            mDrawCompact(cmd, buffer, first, buffer, mCountOffset + first, mDrawCount, stride);
            return;
        }
        for (uint32_t i = 0; i < mDrawCount;)
        {
            const auto count = std::min(mDrawLimit, mDrawCount - i);
            vkCmdDrawIndexedIndirect(cmd, mCommands->vk(command.deviceID),
                mCommandOffset + pass * mCommandStride + i * stride, count, stride);
            i += count;
        }
    }

    VsgVisibility::VsgVisibility(vsg::ref_ptr<vsg::Camera> camera, const VsgVisibility* previous,
        PFN_vkCmdDrawIndexedIndirectCountKHR drawCompact)
        : mDrawCompact(drawCompact)
        , mCamera(camera)
        , mPipeline(previous ? previous->mPipeline : nullptr)
        , mPrevious(previous && previous->mRegions && !previous->mInitial ? previous : nullptr)
        , mOcclusion(!std::getenv("NUMIDIUM_VSG_NO_OCCLUSION"))
        , mMeasureOcclusion(std::getenv("NUMIDIUM_VSG_OCCLUSION_STATS") != nullptr)
    {
    }

    void VsgVisibility::pageRun(
        IndirectMesh& draw, uint32_t page, uint32_t firstIndex, uint32_t indices, uint32_t count, bool blend)
    {
        if (blend)
            mBlendCount += count;
        if (mMeshes.empty() || mMeshes.back().get() != &draw)
        {
            mMeshes.emplace_back(&draw);
            draw.mCommandOffset = mBatches * sizeof(VkDrawIndexedIndirectCommand);
            draw.mDrawCount = 0;
        }
        ++draw.mDrawCount;
        if (page >= mBounds.size())
            mBounds.resize(page + 1);
        const auto first = static_cast<uint32_t>(mInstances.size());
        mInstances.resize(first + count);
        // Consecutive starts delimit a run. firstInstance indexes the shared transform buffer.
        mInstances[mBatches++].mBatch = vsg::uivec4(first, indices, firstIndex, page | (blend ? 0x80000000u : 0u));
    }

    void VsgVisibility::batch(IndirectMesh& mesh, uint32_t count)
    {
        // The first N placement records double as the directory for N batches.
        const auto first = static_cast<uint32_t>(mInstances.size());
        mInstances.resize(first + count);
        mInstances[mMeshes.size()].mBatch = vsg::uivec4(first, first + count, mesh.indexCount, 0);
        mesh.mCommandOffset = mMeshes.size() * sizeof(VkDrawIndexedIndirectCommand);
        mesh.mTransformOffset = first * sizeof(vsg::mat4);
        mMeshes.emplace_back(&mesh);
        ++mBatches;
    }

    uint32_t VsgVisibility::add(const IndirectMesh& mesh, const vsg::dmat4& matrix)
    {
        const auto index = mNext++;
        update(index, mesh.mSphere, matrix, true);
        if (!mBounds.empty())
        {
            const auto& sphere = mInstances[index].mSphere;
            auto& box = mBounds[mInstances[mBatches - 1].mBatch.w & 0x7fffffffu];
            box.add(vsg::dvec3(sphere.xyz) - vsg::dvec3(sphere.w, sphere.w, sphere.w));
            box.add(vsg::dvec3(sphere.xyz) + vsg::dvec3(sphere.w, sphere.w, sphere.w));
        }
        if (mOcclusion)
            for (auto face : mesh.mFaces)
            {
                if (mFaces.size() >= 32768)
                    break;
                face.a.w = std::bit_cast<float>(index);
                mFaces.push_back(face);
            }
        return index;
    }

    vsg::dsphere worldBound(const vsg::dsphere& sphere, const vsg::dmat4& matrix)
    {
        // Bound even nonuniform scales and shear with the largest absolute
        // row sum of M^T M (equal to scale squared for a rigid placement).
        const vsg::dvec3 axes[]{ vsg::dvec3(matrix[0].xyz), vsg::dvec3(matrix[1].xyz), vsg::dvec3(matrix[2].xyz) };
        double factor = 0;
        for (const auto& a : axes)
        {
            double sum = 0;
            for (const auto& b : axes)
                sum += std::abs(vsg::dot(a, b));
            factor = std::max(factor, sum);
        }
        return vsg::dsphere(matrix * sphere.center, sphere.radius * std::sqrt(factor) + .1);
    }

    void VsgVisibility::update(uint32_t index, const vsg::dsphere& sphere, const vsg::dmat4& matrix, bool enabled)
    {
        auto& instance = mInstances[index];
        const auto model = vsg::mat4(matrix);
        if (!mInitial && model == instance.mMatrix && enabled == (instance.mSphere.w >= 0))
            return;
        instance.mMatrix = model;
        const auto bound = worldBound(sphere, matrix);
        instance.mSphere = vsg::vec4(vsg::dvec4(bound.center, enabled ? bound.radius : -1.));
        if (!mInitial)
            mDirty.push_back(index);
    }

    void VsgVisibility::compile(vsg::Context& context)
    {
        if (mSet || mMeshes.empty())
            return;
        static_assert(sizeof(Instance) == 96 && sizeof(IndirectMesh::Face) == 48);
        static_assert(sizeof(Page) == 64 && scenePassCount <= 12);
        for (const auto& box : mBounds)
        {
            const auto center = (box.min + box.max) * .5;
            mPages.push_back({ vsg::vec4(vsg::dvec4(center, vsg::length(box.max - center) + .5)) });
        }
        mBounds.clear();
        mFaceCount = static_cast<uint32_t>(mFaces.size());
        vsg::DescriptorSetLayoutBindings bindings;
        vsg::Descriptors descriptors;
        // Each scenery slot owns its own buffers. The record barrier orders
        // writes after earlier submissions. Host-mapped order lists stay private.
        unsigned reused = 0;
        const auto allocate = [&](VkDeviceSize bytes, VkBufferUsageFlags usage, vsg::ref_ptr<vsg::Buffer> buffer,
                                  VkMemoryPropertyFlags properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) {
            if (buffer && buffer->size >= bytes && buffer->size / 4 <= bytes)
                ++reused;
            else
            {
                const auto capacity = !mPages.empty() && properties == VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                    ? (bytes + bytes / 8 + 255) & ~VkDeviceSize(255)
                    : bytes;
                buffer = vsg::createBufferAndMemory(context.device.get(), capacity,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | usage, VK_SHARING_MODE_EXCLUSIVE, properties);
            }
            if (!buffer)
                throw std::runtime_error("Cannot allocate VSG visibility storage");
            const auto binding = static_cast<uint32_t>(bindings.size());
            bindings.push_back({ binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr });
            descriptors.push_back(
                vsg::DescriptorBuffer::create(vsg::BufferInfoList{ vsg::BufferInfo::create(buffer.get(), 0, bytes) },
                    binding, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER));
            return buffer;
        };
        mInput = allocate(mInstances.size() * sizeof(Instance), VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            mPrevious ? mPrevious->mInput : nullptr);
        // One allocation per output, with non-overlapping runs per view.
        // Switching effects does not invalidate the compiled model resources.
        const VkDeviceSize transformStride = mInstances.size() * sizeof(vsg::mat4);
        const VkDeviceSize commandStride = mBatches * sizeof(VkDrawIndexedIndirectCommand);
        auto transforms = allocate(scenePassCount * transformStride, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            mPrevious ? mPrevious->mMeshes.front()->mTransforms : nullptr);
        const auto& limits = context.device->getPhysicalDevice()->getProperties().limits;
        const VkDeviceSize commandCount = scenePassCount * VkDeviceSize(mBatches) + 2ull * mBlendCount;
        VkDeviceSize commandBytes = commandCount * sizeof(VkDrawIndexedIndirectCommand);
        const VkDeviceSize counters = scenePassCount * commandStride;
        // The high bit marks blended runs. When possible pack a 15-bit offset within
        // the group alongside the page number, preserving the full range otherwise.
        if (mDrawCompact && mPages.size() <= 65536 && commandBytes + counters <= limits.maxStorageBufferRange
            && std::all_of(mMeshes.begin(), mMeshes.end(), [&](const auto& mesh) {
                   return mesh->mDrawCount <= 32768 && mesh->mDrawCount <= limits.maxDrawIndirectCount;
               }))
        {
            mCountBase = static_cast<uint32_t>(commandCount);
            for (auto& mesh : mMeshes)
            {
                const auto first = mesh->mCommandOffset / sizeof(VkDrawIndexedIndirectCommand);
                for (uint32_t i = 0; i < mesh->mDrawCount; ++i)
                    mInstances[first + i].mBatch.w |= i << 16;
                mesh->mDrawCompact = mDrawCompact;
                mesh->mCountOffset = commandBytes;
            }
            commandBytes += counters;
            Log(Debug::Verbose) << "VSG compact indirect groups: " << mMeshes.size();
        }
        mCommands = allocate(commandBytes, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            mPrevious ? mPrevious->mCommands : nullptr);
        mDepth = allocate(hierarchyBytes + mFaces.size() * sizeof(IndirectMesh::Face),
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            mPrevious ? mPrevious->mDepth : nullptr);
        // The two fenced readback records follow any transparent order lists.
        // Non-paged models need no additional shader binding or storage descriptor.
        constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        VkDeviceSize readbackBytes = 2 * sizeof(vsg::uivec4);
        if (!mPages.empty())
        {
            if (mBatches >= (1u << 22))
                throw std::runtime_error("Too many transparent page runs");
            readbackBytes += 4ull * (1 + mBlendCount) * sizeof(vsg::uivec4);
            mOrder = allocate(
                readbackBytes, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, nullptr, host);
            mRegions = allocate(mPages.size() * sizeof(Page), VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                mPrevious ? mPrevious->mRegions : nullptr);
            if (std::getenv("NUMIDIUM_STREAM_PROFILE"))
                Log(Debug::Info) << "VSG page buffer reuse: " << reused << " of 5";
        }
        else
            mOrder = vsg::createBufferAndMemory(
                context.device.get(), readbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, host);
        if (!mOrder)
            throw std::runtime_error("Cannot allocate visibility readback");
        const auto id = context.device->deviceID;
        mMemory = mOrder->getDeviceMemory(id);
        void* mapped = nullptr;
        if (mMemory->map(mOrder->getMemoryOffset(id), readbackBytes, 0, &mapped) != VK_SUCCESS)
            throw std::runtime_error("Cannot map visibility buffer");
        mMapped = static_cast<vsg::uivec4*>(mapped);
        if (mRegions)
            for (unsigned i = 0; i < 4; ++i)
                mMapped[i * (1 + mBlendCount)] = vsg::uivec4{ 0, 1, 1, 0 };
        for (auto& mesh : mMeshes)
        {
            if (!mPages.empty())
                mesh->mDrawLimit = context.device->getPhysicalDevice()->getProperties().limits.maxDrawIndirectCount;
            mesh->mCommandStride = commandStride;
            mesh->mTransformStride = transformStride;
            mesh->mTransforms = transforms;
            mesh->mCommands = mCommands;
        }
        if (!mPipeline)
        {
            auto setLayout = vsg::DescriptorSetLayout::create(bindings);
            auto layout = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ setLayout },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Params) } });
            auto stage = vsg::ShaderStage::create(VK_SHADER_STAGE_COMPUTE_BIT, "main",
                mPages.empty()
                    ? vsg::ShaderModule::SPIRV(std::begin(visibility_comp), std::end(visibility_comp))
                    : vsg::ShaderModule::SPIRV(std::begin(paged_visibility_comp), std::end(paged_visibility_comp)));
            mPipeline = vsg::ComputePipeline::create(layout.get(), stage.get());
        }
        mPipeline->compile(context);
        mSet = vsg::DescriptorSet::create(mPipeline->layout->setLayouts.front(), descriptors);
        mSet->compile(context);
        Log(Debug::Verbose) << "VSG visibility: " << mInstances.size() << " placements in " << mBatches
                            << " indirect batches, " << mFaceCount << " occluder triangles, " << mPages.size()
                            << " page bounds, " << mMeshes.size() << " draw groups";
    }

    VsgVisibility::~VsgVisibility()
    {
        if (mMapped)
            mMemory->unmap();
    }

    uint32_t VsgVisibility::orderBase(unsigned view) const
    {
        return (2 * mSlot + view) * (1 + mBlendCount);
    }

    uint32_t VsgVisibility::commandBase(unsigned view) const
    {
        return scenePassCount * mBatches + view * mBlendCount;
    }

    void VsgVisibility::order(unsigned view, uint32_t first, std::span<const vsg::uivec4> keys)
    {
        if (view >= 2 || !mMapped || first + keys.size() > mBlendCount)
            throw std::logic_error("Invalid VSG transparent sort range");
        auto* list = mMapped + orderBase(view);
        // The low 22 bits address a mesh run. Pack the local sort
        // interval in the remaining bits (up to 32 commands per group).
        for (uint32_t i = 0; i < keys.size(); ++i)
        {
            auto key = keys[i];
            key.y |= (i << 22) | (static_cast<uint32_t>(keys.size() - 1) << 27);
            list[first + i + 1] = key;
        }
        const auto count = first + static_cast<uint32_t>(keys.size());
        *list = vsg::uivec4{ (count + 63) / 64, 1, 1, count };
    }

    void VsgVisibility::drawOrdered(vsg::CommandBuffer& command, unsigned view, uint32_t first, uint32_t count) const
    {
        constexpr auto stride = sizeof(VkDrawIndexedIndirectCommand);
        vkCmdDrawIndexedIndirect(
            command.vk(), mCommands->vk(command.deviceID), (commandBase(view) + first) * stride, count, stride);
    }

    void VsgVisibility::prepare(const AuxiliaryViews& auxiliary, unsigned slot)
    {
        if (slot >= 2)
            throw std::logic_error("Invalid transparent frame slot");
        mSlot = slot;
        // Read only the completed frame slot. No extra waits or readbacks
        // are introduced when the optional diagnostic is off.
        const bool measure = (auxiliary.mStats && auxiliary.mStats->mDetailed)
            || (mMeasureOcclusion && (!mBounds.empty() || mRegions));
        if (measure != mMeasureDraws)
        {
            mMeasureDraws = measure;
            mViewsChanged = true;
            mPending.fill(false);
            mCounts.reset();
        }
        if (mMapped && mPending[slot])
        {
            mCounts = mMapped[counter()];
            if (mMeasureOcclusion && mRegions)
                mRejected += mCounts->x;
            mPending[slot] = false;
        }
        if (auto* stats = auxiliary.mStats)
        {
            auto& pages = mBounds.empty() && !mRegions ? stats->mModels : stats->mPages;
            pages.mPlacements = static_cast<unsigned>(mInstances.size());
            pages.mOpaque = pages.mPlacements - mBlendCount;
            pages.mRuns = mBatches;
            pages.mGroups = static_cast<unsigned>(mMeshes.size());
            pages.mRegions = static_cast<unsigned>(mPages.size());
            if (mCounts)
            {
                pages.mReady = true;
                pages.mVisible = mCounts->y;
                pages.mTriangles = mCounts->z;
                pages.mDraws = mCounts->w;
            }
        }
        if (mRegions && mMeasureOcclusion && mFaceCount)
        {
            if (++mSamples == 120)
            {
                Log(Debug::Info) << "VSG paged Hi-Z: rejected=" << mRejected << " samples=" << mSamples;
                mSamples = 0;
                mRejected = 0;
            }
        }
        if (mRegions)
            for (unsigned view = 0; view < 2; ++view)
                mMapped[orderBase(view)] = vsg::uivec4{ 0, 1, 1, 0 };
        // Snapshot before recording the two graphs in parallel. RenderGraph
        // can update the camera viewport while handling a resize.
        const auto clip = vsg::mat4(mCamera->projectionMatrix->transform() * mCamera->viewMatrix->transform());
        mViewsChanged |= clip != mClip || mAuxiliary != auxiliary;
        mClip = clip;
        mAuxiliary = auxiliary;
    }

    void VsgVisibility::record(vsg::CommandBuffer& command) const
    {
        // Device-local draw and transform ranges persist across submissions.
        // Moving actors can change the interleaving of transparent ranges
        // even when the camera and all static placements stayed put.
        const bool recull = mInitial || mViewsChanged || !mDirty.empty();
        if (!mSet || (!mBlendCount && !recull))
            return;
        if (recull && mMeasureDraws)
            mPending[mSlot] = true;
        mViewsChanged = false;
        const auto cmd = command.vk();
        constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        constexpr auto graphics = VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_VERTEX_INPUT_BIT;
        constexpr auto readWrite = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        barrier(cmd, graphics | compute | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
            compute | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT | readWrite);
        const auto input = mInput->vk(command.deviceID);
        const auto depth = mDepth->vk(command.deviceID);
        if (mInitial)
        {
            if (mRegions)
            {
                const auto instances = uploadChanges(cmd, input, 0, mInstances,
                    mPrevious && mInput == mPrevious->mInput ? &mPrevious->mInstances : nullptr);
                const auto faces = uploadChanges(cmd, depth, hierarchyBytes, mFaces,
                    mPrevious && mDepth == mPrevious->mDepth ? &mPrevious->mFaces : nullptr);
                upload(cmd, mRegions->vk(command.deviceID), 0, mPages.data(), mPages.size() * sizeof(Page));
                if (std::getenv("NUMIDIUM_STREAM_PROFILE"))
                    Log(Debug::Info) << "VSG page input bytes: " << instances + faces << " of "
                                     << mInstances.size() * sizeof(Instance)
                            + mFaces.size() * sizeof(IndirectMesh::Face);
                mPrevious = {};
            }
            else
            {
                upload(cmd, input, 0, mInstances.data(), mInstances.size() * sizeof(Instance));
                upload(cmd, depth, hierarchyBytes, mFaces.data(), mFaces.size() * sizeof(IndirectMesh::Face));
                std::vector<IndirectMesh::Face>().swap(mFaces);
            }
            mInitial = false;
        }
        else if (!mDirty.empty())
        {
            std::sort(mDirty.begin(), mDirty.end());
            for (size_t i = 0; i < mDirty.size();)
            {
                const uint32_t first = mDirty[i++];
                uint32_t last = first;
                while (i < mDirty.size() && mDirty[i] <= last + 1)
                    last = mDirty[i++];
                upload(cmd, input, first * sizeof(Instance), &mInstances[first], (last + 1 - first) * sizeof(Instance));
            }
            mDirty.clear();
        }
        if (recull && mCountBase)
            vkCmdFillBuffer(cmd, mCommands->vk(command.deviceID), mCountBase * sizeof(VkDrawIndexedIndirectCommand),
                VK_WHOLE_SIZE, 0);
        if (recull && mFaceCount)
            vkCmdFillBuffer(cmd, depth, 0, hierarchyBytes, 0);
        else if (recull && mMeasureDraws)
            vkCmdFillBuffer(cmd, depth, counterOffset, sizeof(vsg::uivec4), 0);
        barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, compute, readWrite);

        const auto layout = mPipeline->layout->vk(command.deviceID);
        const auto set = mSet->vk(command.deviceID);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, mPipeline->vk(command.deviceID));
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        static_assert(sizeof(Params) <= 128);
        Params params{ mClip, mBatches, mFaceCount, 0, 0, 0, static_cast<uint32_t>(mPages.size()),
            static_cast<uint32_t>(mInstances.size()), 0, recull && mMeasureDraws ? 1u : 0u, mCountBase };
        auto dispatch = [&](uint32_t count) {
            vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
            vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
        };
        if (recull && mFaceCount)
        {
            const uint32_t counts[]{ mFaceCount * 64u, 2048, 512, 128 };
            for (params.mPass = 0; params.mPass < 4; ++params.mPass)
            {
                dispatch(counts[params.mPass]);
                barrier(cmd, compute, VK_ACCESS_SHADER_WRITE_BIT, compute, readWrite);
            }
        }
        // Cull pages once per view before any material reads its fine bounds.
        // Auxiliary views never consult the main camera's occlusion pyramid.
        for (unsigned pass = mPages.empty() ? 1u : 0u; recull && pass <= 1; ++pass)
        {
            params.mPass = pass == 0 ? 6 : 4;
            const auto view = [&](const vsg::mat4& clip, uint32_t index) {
                params.mClip = clip;
                params.mView = index;
                params.mFaces = index == 0 ? mFaceCount : 0;
                params.mTransformBase = index * params.mInstanceCount;
                params.mDrawBase = index * params.mBatches;
                dispatch(pass == 0 ? params.mPageCount : params.mBatches);
            };
            view(mClip, 0);
            if (mAuxiliary.mReflection)
                view(*mAuxiliary.mReflection, static_cast<uint32_t>(ScenePass::Reflection));
            if (mAuxiliary.mMap)
                view(vsg::mat4(0.f), static_cast<uint32_t>(ScenePass::Map));
            for (unsigned i = 0; i < maxCascades; ++i)
                if (mAuxiliary.mCascades[i])
                    view(*mAuxiliary.mCascades[i], static_cast<uint32_t>(ScenePass::Shadow) + i);
            if (pass == 0)
                barrier(cmd, compute, VK_ACCESS_SHADER_WRITE_BIT, compute, readWrite);
        }
        // The CPU bin fills these lists during parallel recording, before queue
        // submission. Coherent host writes become visible at submission, so no
        // render-thread rendezvous or GPU readback is required.
        if (mBlendCount)
        {
            params.mPass = 5;
            for (unsigned view = 0; view < 2; ++view)
            {
                if (view && !mAuxiliary.mReflection)
                    continue;
                params.mView = view;
                params.mClip = view ? *mAuxiliary.mReflection : mClip;
                params.mFaces = view ? 0 : mFaceCount;
                params.mDrawBase = commandBase(view);
                params.mTransformBase = orderBase(view);
                vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
                vkCmdDispatchIndirect(cmd, mOrder->vk(command.deviceID), orderBase(view) * sizeof(vsg::uivec4));
            }
        }
        if (params.mCounter)
        {
            barrier(cmd, compute | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_TRANSFER_READ_BIT);
            const VkBufferCopy copy{ counterOffset, counter() * sizeof(vsg::uivec4), sizeof(vsg::uivec4) };
            vkCmdCopyBuffer(cmd, depth, mOrder->vk(command.deviceID), 1, &copy);
            barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                VK_ACCESS_HOST_READ_BIT);
        }
        // A group with no survivors reads the transfer clear directly, without
        // an intervening compute write to its count.
        barrier(cmd, compute | VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, graphics,
            VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT);
    }
}
