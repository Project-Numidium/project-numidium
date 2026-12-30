#include "vsgbounce.hpp"

#include <components/debug/debuglog.hpp>
#include <components/render/hierarchy.hpp>
#include <vsg/commands/Commands.h>
#include <vsg/state/BindDescriptorSet.h>
#include <vsg/state/ComputePipeline.h>
#include <vsg/vk/CommandBuffer.h>
#include <vsg/vk/Context.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "bounce.comp.hpp"

namespace MWRender
{
    namespace
    {
        // Keep these in sync with the storage layout in bounce.comp.
        constexpr unsigned width = 32, depth = 20, count = width * width * depth;
        constexpr unsigned faces = count * 6, receivers = faces + faces / 8;
        constexpr unsigned maxLights = 128, maxEmitters = 64, header = 8, batch = 1344;
        constexpr auto storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        struct Triangle
        {
            vsg::vec4 a, b, c;
        };
        static_assert(sizeof(Triangle) * batch <= 65536);

        // The GPU produces the entire cache. Never stage a CPU copy of it.
        struct Scratch final : vsg::Inherit<vsg::DescriptorBuffer, Scratch>
        {
            VkDeviceSize mBytes;
            Scratch(unsigned binding, VkDeviceSize bytes)
                : Inherit(vsg::uintArray::create(1u, 0u), binding, 0, storage)
                , mBytes(bytes)
            {
            }
            void compile(vsg::Context& ctx) override
            {
                auto& info = *bufferInfoList.front();
                if (!info.buffer)
                {
                    const auto& limits = ctx.device->getPhysicalDevice()->getProperties().limits;
                    auto region = ctx.deviceMemoryBufferPools->reserveBuffer(mBytes,
                        std::max<VkDeviceSize>(4, limits.minStorageBufferOffsetAlignment),
                        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                        VK_SHARING_MODE_EXCLUSIVE, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                    if (!region)
                        throw std::runtime_error("Cannot reserve GI storage");
                    info.take(*region);
                    info.data = {};
                }
                vsg::DescriptorBuffer::compile(ctx);
            }
        };

        struct Solve final : vsg::Inherit<vsg::Command, Solve>
        {
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ref_ptr<Scratch> mStream = Scratch::create(2, sizeof(Triangle) * batch);
            std::vector<Triangle> mTriangles;
            bool mRun = false, mBake = false;

            void record(vsg::CommandBuffer& cmd) const override
            {
                if (!mRun)
                    return;
                constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
                constexpr auto fragment = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
                constexpr auto read = VK_ACCESS_SHADER_READ_BIT, write = VK_ACCESS_SHADER_WRITE_BIT;
                constexpr auto upload = VK_ACCESS_TRANSFER_WRITE_BIT;
                const auto barrier
                    = [&](VkPipelineStageFlags from, VkPipelineStageFlags to, VkAccessFlags src, VkAccessFlags dst) {
                          VkMemoryBarrier memory{};
                          memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
                          memory.srcAccessMask = src;
                          memory.dstAccessMask = dst;
                          vkCmdPipelineBarrier(cmd, from, to, 0, 1, &memory, 0, nullptr, 0, nullptr);
                      };
                const auto dispatch = [&](unsigned stage, unsigned size) {
                    const unsigned params[]{ stage, size };
                    vkCmdPushConstants(
                        cmd, mLayout->vk(cmd.deviceID), VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), params);
                    vkCmdDispatch(cmd, (size + 63) / 64, 1, 1);
                };
                barrier(
                    compute | fragment | transfer, compute | transfer, read | write | upload, read | write | upload);
                if (mBake)
                {
                    dispatch(0, count);
                    const auto& stream = *mStream->bufferInfoList.front();
                    // A bounded upload window also accommodates heavily modded rooms without dropping triangles.
                    for (size_t start = 0; start < mTriangles.size(); start += batch)
                    {
                        const unsigned size = static_cast<unsigned>(std::min<size_t>(batch, mTriangles.size() - start));
                        barrier(compute, transfer | compute, read | write, upload | read | write);
                        vkCmdUpdateBuffer(cmd, stream.buffer->vk(cmd.deviceID), stream.offset, size * sizeof(Triangle),
                            mTriangles.data() + start);
                        barrier(transfer, compute, upload, read);
                        dispatch(1, size);
                    }
                    barrier(compute, compute, write, read | write);
                    dispatch(2, receivers);
                    barrier(compute, compute, write, read | write);
                }
                dispatch(3, faces);
                barrier(compute, compute, write, read | write);
                dispatch(4, faces);
                barrier(compute, compute, write, read | write);
                dispatch(5, receivers);
                barrier(compute, fragment, write, read);
            }
        };

        struct Placement
        {
            BounceMesh mMesh;
            vsg::dmat4 mTransform;
            vsg::dvec3 mMin, mMax;
            unsigned mFrame = 0;
        };
    }

    // The coarsest mip provides a stable material colour without a GPU readback.
    vsg::vec3 VsgBounce::averageColour(const vsg::ImageInfo& image, float fallback)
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
        if (size >= 8
            && (format == VK_FORMAT_BC1_RGB_UNORM_BLOCK || format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK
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

    struct VsgBounce::Impl
    {
        vsg::ref_ptr<vsg::Group> mCommands = vsg::Group::create();
        vsg::ref_ptr<Solve> mSolve = Solve::create();
        vsg::ref_ptr<vsg::vec4Array> mInput
            = vsg::vec4Array::create(header + maxLights * 4 + 2 * maxEmitters + width * depth, vsg::vec4{});
        vsg::ref_ptr<vsg::DescriptorBuffer> mField;
        std::unordered_map<const void*, Placement> mPlacements;
        vsg::dvec3 mOrigin{}, mScroll{};
        using Rows = std::array<unsigned, width * depth>;
        Rows mDirty{};
        unsigned mFrame = 0, mLightCount = 0, mEmitterCount = 0, mSettle = 0;
        float mStep = 0, mSpotStrength = 0;
        bool mChanged = false, mReset = false, mGeometry = false;
        int mQuality = 0;

        explicit Impl(int quality)
            : mQuality(quality)
        {
            mInput->properties.dataVariance = vsg::DYNAMIC_DATA;
            mField = Scratch::create(4, (2 + receivers) * sizeof(vsg::vec4));
            // Faces store material and two packed HDR values. All receivers store sky visibility and links.
            const unsigned rays = 8u << quality;
            const auto bytes = 4ull * (count + faces * 8 + receivers * (rays + 1));
            auto cache = Scratch::create(1, bytes);
            Log(Debug::Verbose) << "VSG GI cache: rays=" << rays
                                << " bytes=" << bytes + sizeof(Triangle) * batch + (receivers + 2) * sizeof(vsg::vec4);
            vsg::DescriptorSetLayoutBindings bindings;
            for (unsigned i : { 0u, 1u, 2u, 4u })
                bindings.push_back({ i, storage, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr });
            auto layout
                = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_COMPUTE_BIT, 0, 8 } });
            auto stage = vsg::ShaderStage::create(VK_SHADER_STAGE_COMPUTE_BIT, "main",
                vsg::ShaderModule::SPIRV(std::begin(bounce_comp), std::end(bounce_comp)));
            auto commands = vsg::Commands::create();
            commands->addChild(vsg::BindComputePipeline::create(vsg::ComputePipeline::create(layout, stage)));
            commands->addChild(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_COMPUTE, layout.get(), 0,
                vsg::Descriptors{
                    vsg::DescriptorBuffer::create(mInput, 0, 0, storage), cache, mSolve->mStream, mField }));
            mSolve->mLayout = layout;
            commands->addChild(mSolve);
            mCommands->addChild(commands);
        }
        void set(unsigned index, const vsg::vec4& value)
        {
            auto& old = (*mInput)[index];
            mChanged |= old != value;
            old = value;
        }
        // One bit per cell. Separate edits at opposite ends of the volume must not
        // turn into a full rebake of every surface in between.
        static unsigned columns(int lo, int hi) { return (~0u << lo) & (~0u >> (31 - hi)); }
        template <class F>
        static bool visit(const vsg::dvec3& lo, const vsg::dvec3& hi, F row)
        {
            int first[3], last[3];
            for (int i = 0; i < 3; ++i)
            {
                const int end = i == 2 ? depth : width;
                if (!(hi[i] >= 0 && lo[i] < end))
                    return false;
                first[i] = int(std::max(0., lo[i]));
                last[i] = int(std::min(double(end - 1), hi[i]));
            }
            const unsigned bits = columns(first[0], last[0]);
            for (int z = first[2]; z <= last[2]; ++z)
                for (int y = first[1]; y <= last[1]; ++y)
                    if (row(z * width + y, bits))
                        return true;
            return false;
        }
        void invalidate(const Placement& part)
        {
            if (mReset)
                return;
            visit(part.mMin, part.mMax, [&](unsigned row, unsigned bits) {
                mDirty[row] |= bits;
                mGeometry = true;
                return false;
            });
        }
        bool intersects(const vsg::dvec3& lo, const vsg::dvec3& hi) const
        {
            return visit(lo, hi, [&](unsigned row, unsigned bits) { return mReset || (mDirty[row] & bits) != 0; });
        }
        void scroll()
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                const int delta = int(mScroll[axis]);
                if (!delta)
                    continue;
                Placement slab;
                slab.mMin = { 0., 0., 0. };
                slab.mMax = { width - 1, width - 1, depth - 1 };
                if (delta < 0)
                    slab.mMax[axis] = -delta - 1;
                else
                    slab.mMin[axis] = slab.mMax[axis] + 1 - delta;
                invalidate(slab);
            }
        }
        void publishDirty()
        {
            // A cached ray may cross the edited region. Expand the dirty volume by
            // its maximum reach, including one probe spacing and the origin offset.
            const int range = 9 + 2 * mQuality;
            Rows links = mDirty;
            for (int axis = 0; axis < 3; ++axis)
            {
                const int limit = axis == 2 ? depth : width;
                if (!mScroll[axis])
                    continue;
                // The opposite edge has lost geometry which used to be in range.
                for (int z = 0; z < int(depth); ++z)
                    for (int y = 0; y < int(width); ++y)
                    {
                        int edge = mScroll[axis] > 0 ? 0 : limit - 1;
                        if (!axis)
                            links[z * width + y] |= 1u << edge;
                        else if ((axis == 1 ? y : z) == edge)
                            links[z * width + y] = ~0u;
                    }
            }
            for (int axis = 0; axis < 3; ++axis)
            {
                const Rows previous = links;
                for (int z = 0; z < int(depth); ++z)
                    for (int y = 0; y < int(width); ++y)
                    {
                        const unsigned i = z * width + y;
                        if (links[i] == ~0u)
                            continue;
                        for (int d = 1; d <= range; ++d)
                        {
                            if (!axis)
                                links[i] |= (previous[i] << d) | (previous[i] >> d);
                            else
                            {
                                int coord = axis == 1 ? y : z;
                                int stride = axis == 1 ? 1 : width;
                                if (coord >= d)
                                    links[i] |= previous[i - stride * d];
                                if (coord + d < int(axis == 1 ? width : depth))
                                    links[i] |= previous[i + stride * d];
                            }
                        }
                    }
            }
            for (unsigned i = 0; i < links.size(); ++i)
                set(header + maxLights * 4 + maxEmitters * 2 + i,
                    { float(mDirty[i] & 65535), float(mDirty[i] >> 16), float(links[i] & 65535),
                        float(links[i] >> 16) });
        }
        void upload(const Placement& p)
        {
            if (!intersects(p.mMin, p.mMax))
                return;
            const auto& mesh = p.mMesh;
            const auto vertex = [&](unsigned i) {
                if (mesh.mNative)
                {
                    const auto& v = mesh.mNative->mPositions[i];
                    return (p.mTransform * vsg::dvec3(v.x, v.y, v.z) - mOrigin) / double(mStep);
                }
                return (p.mTransform * vsg::dvec3((*mesh.mPositions)[i]) - mOrigin) / double(mStep);
            };
            const auto pack = [](const vsg::vec3& c, float scale) {
                const auto channel = [scale](float v) { return unsigned(std::clamp(v * scale, 0.f, 255.f)); };
                return float(channel(c.x) + (channel(c.y) << 8) + (channel(c.z) << 16));
            };
            const auto diffuse = pack(mesh.mAlbedo, 255.f), emit = pack(mesh.mEmission, 63.f);
            const auto size = mesh.mNative ? mesh.mNative->mPositions.size() : mesh.mPositions->size();
            const auto append = [&](const auto& indices) {
                for (size_t i = 2; i < indices.size(); i += 3)
                {
                    if (std::max({ indices[i - 2], indices[i - 1], indices[i] }) >= size)
                        continue;
                    const auto a = vertex(indices[i - 2]), b = vertex(indices[i - 1]), c = vertex(indices[i]);
                    vsg::dvec3 lo, hi;
                    for (int j = 0; j < 3; ++j)
                    {
                        lo[j] = std::min({ a[j], b[j], c[j] }) - .01;
                        hi[j] = std::max({ a[j], b[j], c[j] }) + .01;
                    }
                    if (!intersects(lo, hi))
                        continue;
                    mSolve->mTriangles.push_back(
                        { { vsg::vec3(a), diffuse }, { vsg::vec3(b), emit }, { vsg::vec3(c), 0.f } });
                }
            };
            if (mesh.mNative)
                append(mesh.mNative->mIndices);
            else if (mesh.mWide)
                append(*mesh.mWide);
            else
                append(*mesh.mIndices);
        }
    };
    int VsgBounce::quality() const
    {
        return mImpl->mQuality;
    }

    VsgBounce::VsgBounce(int quality)
        : mImpl(std::make_unique<Impl>(quality))
    {
    }

    VsgBounce::~VsgBounce() = default;
    vsg::ref_ptr<vsg::Group> VsgBounce::commands() const
    {
        return mImpl->mCommands;
    }
    vsg::ref_ptr<vsg::DescriptorBuffer> VsgBounce::field() const
    {
        return mImpl->mField;
    }

    void VsgBounce::invalidate()
    {
        // A repopulated model table may reuse draw addresses. Discard both samples and history at the next begin.
        mImpl->mStep = 0;
    }

    void VsgBounce::begin(const vsg::dvec3& eye, const Render::LightingProfile& profile, bool outside)
    {
        auto& g = *mImpl;
        ++g.mFrame;
        g.mChanged = g.mGeometry = false;
        g.mSpotStrength = profile.mSpotlights;
        g.mLightCount = g.mEmitterCount = 0;
        const double step = (profile.mBounceQuality == 1          ? 64
                                    : profile.mBounceQuality == 2 ? 48
                                                                  : 32)
            * (outside ? 2. : 1.);
        const auto snap = [&](double p, double previous, unsigned size) {
            const double center = previous / step + size / 2;
            if (step == g.mStep && std::abs(p / step - center) < 3.)
                return previous / step;
            return std::round(p / (step * 4)) * 4 - size / 2;
        };
        const vsg::dvec3 origin(
            snap(eye.x, g.mOrigin.x, width), snap(eye.y, g.mOrigin.y, width), snap(eye.z, g.mOrigin.z, depth));
        g.mScroll = origin - g.mOrigin / step;
        g.mReset = g.mStep != step || std::abs(g.mScroll.x) >= width || std::abs(g.mScroll.y) >= width
            || std::abs(g.mScroll.z) >= depth;
        g.mStep = static_cast<float>(step);
        g.mOrigin = origin * step;
        g.mDirty.fill(0);
        if (g.mReset)
        {
            g.mScroll = {};
            g.mPlacements.clear();
            g.mGeometry = true;
        }
        else if (g.mScroll != vsg::dvec3{})
        {
            g.scroll();
            for (auto& [key, p] : g.mPlacements)
            {
                p.mMin -= g.mScroll;
                p.mMax -= g.mScroll;
            }
            g.mGeometry = true;
        }
    }

    void VsgBounce::geometry(const void* key, const BounceMesh& mesh, const vsg::dmat4& transform)
    {
        auto& g = *mImpl;
        const auto center = (transform * mesh.mSphere.center - g.mOrigin) / double(g.mStep);
        const double radius = mesh.mSphere.radius
                * std::max(
                    { vsg::length(transform[0].xyz), vsg::length(transform[1].xyz), vsg::length(transform[2].xyz) })
                / g.mStep
            + .01;
        if (center.x < -radius || center.x > width + radius || center.y < -radius || center.y > width + radius
            || center.z < -radius || center.z > depth + radius)
            return;
        auto& p = g.mPlacements[key];
        p.mFrame = g.mFrame;
        if (p.mMesh.mNative == mesh.mNative && p.mMesh.mPositions == mesh.mPositions && p.mTransform == transform
            && p.mMesh.mEmission == mesh.mEmission && p.mMesh.mAlbedo == mesh.mAlbedo)
            return;
        if (p.mMesh.mPositions || p.mMesh.mNative)
            g.invalidate(p);
        p.mMesh = mesh;
        p.mTransform = transform;
        const vsg::dvec3 extent(radius, radius, radius);
        p.mMin = center - extent;
        p.mMax = center + extent;
        g.invalidate(p);
    }

    void VsgBounce::light(const vsg::dvec3& position, float radius, const vsg::vec4& power,
        const Render::LightOverride* spot, const vsg::vec3& direction)
    {
        auto& g = *mImpl;
        if (g.mLightCount == maxLights)
            return;
        const auto pos = vsg::vec3((position - g.mOrigin) / double(g.mStep));
        const float reach = radius / g.mStep;
        if (pos.x < -reach || pos.x > width + reach || pos.y < -reach || pos.y > width + reach || pos.z < -reach
            || pos.z > depth + reach)
            return;
        const unsigned i = header + 4 * g.mLightCount++;
        g.set(i, { pos, reach });
        g.set(i + 1, { power.xyz, spot ? spot->mFalloff : 0.f });
        g.set(i + 2, { direction, spot ? spot->mOuterCos : 0.f });
        const float base = 1.f - g.mSpotStrength;
        const float directed = spot ? g.mSpotStrength * spot->mIntensity : 0.f;
        g.set(
            i + 3, spot ? vsg::vec4(spot->mInnerCos, base + directed * spot->mSpill, base + directed, 0) : vsg::vec4{});
    }

    void VsgBounce::emitter(const vsg::dvec3& position, float radius, const vsg::vec3& radiance)
    {
        auto& g = *mImpl;
        if (!(radius > 0) || g.mEmitterCount == maxEmitters || !(vsg::dot(radiance, radiance) > .0001f))
            return;
        const auto p = vsg::vec3((position - g.mOrigin) / double(g.mStep));
        const float r = std::clamp(radius / g.mStep, .04f, 3.f);
        const float reach = std::max(2.f, r * 5.f);
        if (p.x < -reach || p.y < -reach || p.z < -reach || p.x > width + reach || p.y > width + reach
            || p.z > depth + reach)
            return;
        const unsigned index = header + maxLights * 4 + 2 * g.mEmitterCount++;
        g.set(index, { p, r });
        g.set(index + 1, { radiance, 0.f });
    }

    void VsgBounce::finish(const Render::LightingProfile& profile, const vsg::dvec3& sun, const vsg::vec3& sunlight,
        const vsg::vec4& sky, const vsg::vec3& ambient)
    {
        auto& g = *mImpl;
        std::erase_if(g.mPlacements, [&](const auto& pair) {
            if (pair.second.mFrame == g.mFrame)
                return false;
            g.invalidate(pair.second);
            return true;
        });
        g.mSolve->mBake = g.mGeometry;
        if (g.mGeometry)
        {
            g.mSolve->mTriangles.clear();
            if (!g.mReset)
                g.publishDirty();
            for (const auto& [key, p] : g.mPlacements)
                g.upload(p);
            if (g.mReset || g.mScroll != vsg::dvec3{})
                Log(Debug::Verbose) << "VSG bounce grid: " << g.mSolve->mTriangles.size()
                                    << " triangles, spacing=" << g.mStep << " lights=" << g.mLightCount
                                    << " scroll=" << !g.mReset;
        }
        if (g.mEmitterCount && (*g.mInput)[7].w == 0)
            Log(Debug::Verbose) << "VSG GI live emitters: " << g.mEmitterCount;
        g.set(0, { vsg::vec3(g.mOrigin), g.mStep });
        g.set(1, { float(g.mLightCount), float(g.mQuality), profile.mWorldBounce, profile.mBounceScattering });
        g.set(2, { vsg::vec3(sun), profile.mQuadraticAttenuation });
        g.set(3, { sunlight, profile.mEmissiveBoost });
        g.set(4, { vsg::vec3(g.mScroll), float(g.mReset) });
        g.set(5, { ambient, float(g.mGeometry) });
        g.set(6, sky);
        g.set(7, { vsg::vec3(g.mOrigin / double(g.mStep)), float(g.mEmitterCount) });
        if (g.mChanged)
            g.mInput->dirty();
        if (g.mChanged || g.mGeometry)
            g.mSettle = 8;
        g.mSolve->mRun = g.mSettle > 0;
        if (g.mSettle)
            --g.mSettle;
    }
}
