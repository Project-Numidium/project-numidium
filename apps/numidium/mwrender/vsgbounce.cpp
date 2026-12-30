#include "vsgbounce.hpp"

#include <components/debug/debuglog.hpp>
#include <vsg/commands/Commands.h>
#include <vsg/state/BindDescriptorSet.h>
#include <vsg/state/ComputePipeline.h>
#include <vsg/vk/CommandBuffer.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "bounce.comp.hpp"

namespace MWRender
{
    namespace
    {
        constexpr unsigned width = 32, depth = 20, count = width * width * depth;
        constexpr unsigned maxLights = 128;

        // Bind once, then inject, exchange light between patches and gather
        // the second bounce into free space. All views read the same field.
        struct Solve final : vsg::Inherit<vsg::Command, Solve>
        {
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            bool mRun = false;
            void record(vsg::CommandBuffer& cmd) const override
            {
                if (!mRun)
                    return;
                constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
                constexpr auto fragment = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                constexpr auto read = VK_ACCESS_SHADER_READ_BIT;
                constexpr auto write = VK_ACCESS_SHADER_WRITE_BIT;
                const auto barrier
                    = [&](VkPipelineStageFlags from, VkPipelineStageFlags to, VkAccessFlags src, VkAccessFlags dst) {
                          VkMemoryBarrier memory{};
                          memory.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
                          memory.srcAccessMask = src;
                          memory.dstAccessMask = dst;
                          vkCmdPipelineBarrier(cmd, from, to, 0, 1, &memory, 0, nullptr, 0, nullptr);
                      };
                barrier(compute | fragment | VK_PIPELINE_STAGE_TRANSFER_BIT, compute,
                    read | write | VK_ACCESS_TRANSFER_WRITE_BIT, read | write);
                for (unsigned pass = 0; pass < 3; ++pass)
                {
                    if (pass)
                        barrier(compute, compute, write, read | write);
                    vkCmdPushConstants(cmd, mLayout->vk(cmd.deviceID), VK_SHADER_STAGE_COMPUTE_BIT, 0, 4, &pass);
                    vkCmdDispatch(cmd, count / 64, 1, 1);
                }
                barrier(compute, fragment, write, read);
            }
        };

        struct Sample
        {
            unsigned mCell;
            vsg::vec3 mNormal;
            float mArea;
        };

        struct Placement
        {
            const BounceMesh* mMesh = nullptr;
            vsg::dmat4 mTransform;
            std::vector<Sample> mSamples;
            vsg::vec3 mAlbedo, mEmission;
            unsigned mFrame = 0;
        };

        struct Cell
        {
            vsg::vec3 mNormal, mAlbedo, mEmission;
            float mArea = 0;
        };
    }

    struct VsgBounce::Impl
    {
        vsg::ref_ptr<vsg::Group> mCommands = vsg::Group::create();
        vsg::ref_ptr<Solve> mSolve = Solve::create();
        vsg::ref_ptr<vsg::vec4Array> mInput = vsg::vec4Array::create(5 + maxLights * 4, vsg::vec4{});
        vsg::ref_ptr<vsg::vec4Array> mGrid = vsg::vec4Array::create(count * 3, vsg::vec4{});
        vsg::ref_ptr<vsg::DescriptorBuffer> mField;
        std::vector<Cell> mCells = std::vector<Cell>(count);
        // Temporary indices merge all triangle samples in a placement and cell.
        std::vector<unsigned> mSampleIndices = std::vector<unsigned>(count, count);
        float mSpotStrength = 0;
        std::unordered_map<const void*, Placement> mPlacements;
        vsg::dvec3 mOrigin{};
        unsigned mFrame = 0, mLightCount = 0, mSettle = 0;
        float mStep = 0;
        bool mChanged = false, mGeometry = false, mReset = false;

        Impl()
        {
            constexpr auto storage = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            mInput->properties.dataVariance = mGrid->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto output = vsg::vec4Array::create(2 + 3 * count, vsg::vec4{});
            mField = vsg::DescriptorBuffer::create(output, 4, 0, storage);
            vsg::DescriptorSetLayoutBindings bindings;
            for (unsigned i : { 0u, 1u, 4u })
                bindings.push_back({ i, storage, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr });
            auto layout
                = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ vsg::DescriptorSetLayout::create(bindings) },
                    vsg::PushConstantRanges{ { VK_SHADER_STAGE_COMPUTE_BIT, 0, 4 } });
            auto stage = vsg::ShaderStage::create(VK_SHADER_STAGE_COMPUTE_BIT, "main",
                vsg::ShaderModule::SPIRV(std::begin(bounce_comp), std::end(bounce_comp)));
            auto commands = vsg::Commands::create();
            commands->addChild(vsg::BindComputePipeline::create(vsg::ComputePipeline::create(layout, stage)));
            commands->addChild(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_COMPUTE, layout.get(), 0,
                vsg::Descriptors{ vsg::DescriptorBuffer::create(mInput, 0, 0, storage),
                    vsg::DescriptorBuffer::create(mGrid, 1, 0, storage), mField }));
            mSolve->mLayout = layout;
            commands->addChild(mSolve);
            mCommands->addChild(commands);
        }

        void apply(const Placement& part, float sign)
        {
            for (const auto& sample : part.mSamples)
            {
                auto& cell = mCells[sample.mCell];
                const float area = sign * sample.mArea;
                cell.mNormal += sample.mNormal * area;
                cell.mAlbedo += part.mAlbedo * area;
                cell.mEmission += part.mEmission * area;
                cell.mArea += area;
                if (cell.mArea < 1e-5f)
                    cell = {};
            }
            mGeometry |= !part.mSamples.empty();
        }

        void set(unsigned index, const vsg::vec4& value)
        {
            auto& old = (*mInput)[index];
            mChanged |= old != value;
            old = value;
        }
    };

    VsgBounce::VsgBounce()
        : mImpl(std::make_unique<Impl>())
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

    void VsgBounce::begin(const vsg::dvec3& eye, const Render::LightingProfile& profile)
    {
        auto& g = *mImpl;
        ++g.mFrame;
        g.mChanged = g.mGeometry = false;
        g.mSpotStrength = profile.mSpotlights;
        g.mLightCount = 0;
        const double step = profile.mBounceQuality == 1 ? 64 : profile.mBounceQuality == 2 ? 48 : 32;
        // Hysteresis keeps head bob and small movements across a boundary from rebuilding the field.
        const auto snap = [&](double p, double previous, unsigned size) {
            const double center = previous / step + size / 2;
            if (step == g.mStep && std::abs(p / step - center) < 3.)
                return previous / step;
            return std::round(p / (step * 4)) * 4 - size / 2;
        };
        const vsg::dvec3 origin(
            snap(eye.x, g.mOrigin.x, width), snap(eye.y, g.mOrigin.y, width), snap(eye.z, g.mOrigin.z, depth));
        g.mReset = g.mStep != step || g.mOrigin != origin * step;
        if (g.mReset)
        {
            g.mStep = static_cast<float>(step);
            g.mOrigin = origin * step;
            g.mPlacements.clear();
            std::fill(g.mCells.begin(), g.mCells.end(), Cell{});
            g.mGeometry = true;
        }
    }

    void VsgBounce::geometry(const void* key, const BounceMesh& mesh, const vsg::dmat4& transform)
    {
        auto& g = *mImpl;
        auto& part = g.mPlacements[key];
        part.mFrame = g.mFrame;
        if (part.mMesh == &mesh && part.mTransform == transform)
            return;
        g.apply(part, -1);
        part.mSamples.clear();
        part.mMesh = &mesh;
        part.mTransform = transform;
        part.mAlbedo = mesh.mAlbedo;
        part.mEmission = mesh.mEmission;
        const auto& indices = *mesh.mIndices;
        const auto vertex = [&](unsigned i) {
            const auto p = transform * vsg::dvec3((*mesh.mPositions)[indices[i]]);
            return vsg::vec3((p - g.mOrigin) / double(g.mStep));
        };
        for (unsigned i = 2; i < indices.size(); i += 3)
        {
            if (std::max({ indices[i - 2], indices[i - 1], indices[i] }) >= mesh.mPositions->size())
                continue;
            auto a = vertex(i - 2), b = vertex(i - 1), c = vertex(i);
            if (std::max({ a.x, b.x, c.x }) < 0 || std::min({ a.x, b.x, c.x }) >= width
                || std::max({ a.y, b.y, c.y }) < 0 || std::min({ a.y, b.y, c.y }) >= width
                || std::max({ a.z, b.z, c.z }) < 0 || std::min({ a.z, b.z, c.z }) >= depth)
                continue;
            const auto normal = vsg::cross(b - a, c - a);
            const float area = vsg::length(normal);
            if (!(area > .0002f && std::isfinite(area)))
                continue;
            // Subdivide in barycentric space, preserving the triangle's integrated area.
            const float longest = std::max({ vsg::length(b - a), vsg::length(c - a), vsg::length(c - b) });
            const int n = static_cast<int>(std::clamp(std::ceil(longest * 1.5f), 1.f, 64.f));
            const float weight = area / (n * (n + 1));
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n - y; ++x)
                {
                    const auto p = a + (b - a) * ((x + 1.f / 3) / n) + (c - a) * ((y + 1.f / 3) / n);
                    if (!(p.x >= 0 && p.x < width && p.y >= 0 && p.y < width && p.z >= 0 && p.z < depth))
                        continue;
                    const auto cell = unsigned(p.x) + width * (unsigned(p.y) + width * unsigned(p.z));
                    auto& slot = g.mSampleIndices[cell];
                    if (slot == count)
                    {
                        slot = static_cast<unsigned>(part.mSamples.size());
                        part.mSamples.push_back({ cell, {}, 0.f });
                    }
                    auto& sample = part.mSamples[slot];
                    sample.mNormal += normal * (weight / area);
                    sample.mArea += weight;
                }
        }
        for (auto& sample : part.mSamples)
        {
            g.mSampleIndices[sample.mCell] = count;
            sample.mNormal /= sample.mArea;
        }
        g.apply(part, 1);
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
        const unsigned i = 5 + 4 * g.mLightCount++;
        g.set(i, { pos, reach });
        g.set(i + 1, { power.xyz, spot ? spot->mFalloff : 0.f });
        g.set(i + 2, { direction, spot ? spot->mOuterCos : 0.f });
        const float base = 1.f - g.mSpotStrength;
        const float directed = spot ? g.mSpotStrength * spot->mIntensity : 0.f;
        g.set(
            i + 3, spot ? vsg::vec4(spot->mInnerCos, base + directed * spot->mSpill, base + directed, 0) : vsg::vec4{});
    }

    void VsgBounce::finish(const Render::LightingProfile& profile, const vsg::dvec3& sun, const vsg::vec3& sunlight)
    {
        auto& g = *mImpl;
        std::erase_if(g.mPlacements, [&](const auto& pair) {
            if (pair.second.mFrame == g.mFrame)
                return false;
            g.apply(pair.second, -1);
            return true;
        });
        if (g.mGeometry)
        {
            unsigned occupied = 0;
            for (unsigned i = 0; i < count; ++i)
            {
                auto& c = g.mCells[i];
                auto& grid = *g.mGrid;
                const float inverse = c.mArea > 0 ? 1.f / c.mArea : 0;
                grid[3 * i] = { c.mNormal * inverse, std::min(1.f, c.mArea) };
                grid[3 * i + 1] = { c.mAlbedo * inverse, 0.f };
                grid[3 * i + 2] = { c.mEmission * inverse, 0.f };
                occupied += c.mArea > .02f;
            }
            if (g.mReset)
                Log(Debug::Verbose) << "VSG bounce grid: " << occupied << " patches, spacing=" << g.mStep
                                    << " lights=" << g.mLightCount;
            g.mGrid->dirty();
        }
        g.set(0, { vsg::vec3(g.mOrigin), g.mStep });
        g.set(1,
            { float(g.mLightCount), float(profile.mBounceQuality), profile.mWorldBounce, profile.mBounceScattering });
        g.set(2, { vsg::vec3(sun), profile.mQuadraticAttenuation });
        g.set(3, { sunlight, profile.mEmissiveBoost });
        g.set(4, { float(g.mReset), 0, 0, 0 });
        if (g.mChanged)
            g.mInput->dirty();
        if (g.mChanged || g.mGeometry)
            g.mSettle = 8;
        g.mSolve->mRun = g.mSettle > 0;
        if (g.mSettle)
            --g.mSettle;
    }
}
