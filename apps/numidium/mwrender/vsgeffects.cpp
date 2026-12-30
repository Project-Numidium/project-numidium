#include "vsgeffects.hpp"

#include "map_interior.frag.hpp"
#include "map_terrain.frag.hpp"
#include "shadow.frag.hpp"
#include "vsgactors.hpp"
#include "vsgexterior.hpp"
#include "vsgframe.hpp"
#include "vsgpages.hpp"
#include "vsgviews.hpp"

#include <components/debug/debuglog.hpp>
#include <components/settings/shadermanager.hpp>
#include <components/settings/values.hpp>

#include <vsg/all.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <optional>
#include <set>
#include <utility>

#include "clouds.frag.hpp"
#include "composite.frag.hpp"
#include "composite.vert.hpp"

namespace MWRender
{
    struct VsgEffects::ShadowCache
    {
        struct Layer
        {
            double mRadius = 0, mReach = 0, mUpdated = 0;
            vsg::dvec3 mCenter, mSun;
            vsg::dmat4 mClip;
            bool mDirty = true;
        };
        std::array<Layer, maxCascades> mLayers;
        unsigned mHits = 0, mRequests = 0, mNearHits = 0;
    };

    void VsgEffects::report(Misc::Performance& stats) const
    {
        stats.mCascadeCount = static_cast<unsigned>(mCascades.size());
        if (mCache)
            for (unsigned i = 0; i < stats.mCascadeCount; ++i)
                stats.mCascadeHits += !mCache->mLayers[i].mDirty;
        if (mReflection)
        {
            const auto area = mReflection->viewportState->scissors.front().extent;
            stats.mReflectionCoverage
                = double(area.width) * area.height / (mConfig.mReflectionExtent * mConfig.mReflectionExtent);
        }
    }

    void VsgEffects::invalidateShadows()
    {
        if (mCache)
            for (auto& layer : mCache->mLayers)
                layer.mDirty = true;
    }

    void addMapStage(vsg::ShaderStages& stages, bool terrain)
    {
        auto map = vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
            terrain ? vsg::ShaderModule::SPIRV(std::begin(map_terrain), std::end(map_terrain))
                    : vsg::ShaderModule::SPIRV(std::begin(map_interior), std::end(map_interior)));
        map->mask = sceneMask(ScenePass::Map);
        stages.push_back(map);
    }

    void addShadowStage(vsg::ShaderStages& stages)
    {
        stages.back()->mask = colorViews;
        auto shadow = vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
            vsg::ShaderModule::SPIRV(std::begin(shadow_frag), std::end(shadow_frag)));
        shadow->mask = shadowViews;
        stages.push_back(shadow);
        addMapStage(stages, false);
    }

    vsg::ref_ptr<vsg::DescriptorSetLayout> environmentLayout()
    {
        return vsg::DescriptorSetLayout::create(vsg::DescriptorSetLayoutBindings{
            { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
            { 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
            { 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
            { 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr },
            { 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr } });
    }

    namespace
    {
        using Image = vsg::ref_ptr<vsg::ImageInfo>;

        struct Projection final : vsg::Inherit<vsg::ProjectionMatrix, Projection>
        {
            vsg::dmat4 mMatrix;
            vsg::dmat4 transform() const override { return mMatrix; }
        };

        // Keep the view block in lockstep with environment.glsl.
        constexpr unsigned coneOffset = 23 + 4 * maxCascades;
        constexpr unsigned viewVectors = coneOffset + 2 * Render::LightGrid::capacity;
        static_assert(viewVectors * sizeof(vsg::vec4) <= 16384);

        vsg::ref_ptr<vsg::vec4Array> viewData()
        {
            auto data = vsg::vec4Array::create(viewVectors, vsg::vec4{});
            (*data)[0].w = -1;
            for (unsigned i = 0; i < 4; ++i)
                (*data)[4 + i][i] = 1;
            return data;
        }

        vsg::ref_ptr<vsg::BindDescriptorSet> environmentBinding(
            vsg::ref_ptr<vsg::vec4Array> data, Image shadows, Image sky, Image clouds = {},
            vsg::ref_ptr<vsg::DescriptorBuffer> field = {})
        {
            // Vulkan requires valid descriptors even when an effect is disabled.
            const auto fallback = [](VkImageViewType type) {
                auto pixel = vsg::ubvec4Array2D::create(1, 1, vsg::ubvec4(0, 0, 0, 0));
                pixel->properties.format = VK_FORMAT_R8G8B8A8_UNORM;
                pixel->properties.imageViewType = static_cast<int8_t>(type);
                return vsg::ImageInfo::create(vsg::Sampler::create(), pixel);
            };
            auto layout = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ environmentLayout() },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            return vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, layout.get(), 0,
                vsg::Descriptors{ vsg::DescriptorBuffer::create(data, 0),
                    vsg::DescriptorImage::create(shadows ? shadows : fallback(VK_IMAGE_VIEW_TYPE_2D_ARRAY), 1),
                    vsg::DescriptorImage::create(sky ? sky : fallback(VK_IMAGE_VIEW_TYPE_2D), 2),
                    vsg::DescriptorImage::create(clouds ? clouds : fallback(VK_IMAGE_VIEW_TYPE_2D), 3),
                    field ? field : vsg::DescriptorBuffer::create(
                        vsg::vec4Array::create(3U, vsg::vec4{}), 4, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) });
        }

        vsg::ref_ptr<vsg::Group> litView(vsg::ref_ptr<vsg::Node> root, vsg::ref_ptr<vsg::vec4Array> data,
            Image shadows = {}, Image sky = {}, vsg::ref_ptr<vsg::BindDescriptorSet> foreground = {}, Image clouds = {},
            vsg::ref_ptr<vsg::DescriptorBuffer> field = {})
        {
            auto group = vsg::StateGroup::create();
            auto binding = environmentBinding(data, shadows, sky, clouds, field);
            if (foreground)
            {
                // A VSG bin saves inherited state, including set zero. Select the
                // camera-side environment when the saved draws are replayed.
                auto select = vsg::StateSwitch::create();
                select->slot = binding->slot;
                select->add(sceneMask(ScenePass::Main), binding);
                select->add(foregroundMask, foreground);
                group->add(select);
            }
            else
                group->add(binding);
            group->addChild(root);
            return group;
        }

        Image shadowArray(vsg::Device* device, unsigned size, unsigned layers)
        {
            auto image = vsg::Image::create();
            image->imageType = VK_IMAGE_TYPE_2D;
            image->mipLevels = 1;
            image->arrayLayers = layers;
            image->format = VK_FORMAT_D32_SFLOAT;
            image->extent = { size, size, 1 };
            image->usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            image->compile(device);
            image->allocateAndBindMemory(device);
            auto view = vsg::ImageView::create(image, VK_IMAGE_ASPECT_DEPTH_BIT);
            view->viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
            view->subresourceRange.layerCount = layers;
            view->compile(device);
            auto sampler = vsg::Sampler::create();
            sampler->addressModeU = sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sampler->minFilter = sampler->magFilter = VK_FILTER_NEAREST;
            sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            sampler->maxLod = 0;
            return vsg::ImageInfo::create(sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        // Attachments stay on the graphics queue. Before the next pass writes
        // them, wait for the last frame's fragment reads to finish.
        enum class DepthPass
        {
            Clear,
            Cache,
            Overlay,
            None
        };

        struct Target
        {
            vsg::ref_ptr<vsg::RenderGraph> mGraph = vsg::RenderGraph::create();
            Image mColor, mDepth;

            Target(vsg::Window& window, unsigned w, unsigned h, VkFormat format, bool temporal = false, Image array = {},
                unsigned layer = 0, DepthPass mode = DepthPass::Clear)
            {
                auto* device = window.getDevice().get();
                const auto create = [&](bool depth) {
                    auto image = vsg::Image::create();
                    image->imageType = VK_IMAGE_TYPE_2D;
                    image->mipLevels = image->arrayLayers = 1;
                    image->format = depth ? VK_FORMAT_D32_SFLOAT : format;
                    image->extent = { w, h, 1 };
                    image->usage = VK_IMAGE_USAGE_SAMPLED_BIT
                        | (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
                    if (temporal)
                        image->usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                    auto view = vsg::createImageView(
                        device, image, depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
                    auto sampler = vsg::Sampler::create();
                    sampler->addressModeU = sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    sampler->maxLod = 0;
                    if (depth)
                    {
                        sampler->minFilter = sampler->magFilter = VK_FILTER_NEAREST;
                        sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
                    }
                    return vsg::ImageInfo::create(sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                };
                const bool depthOnly = bool(array);
                if (depthOnly)
                {
                    auto slice = vsg::ImageView::create(array->imageView->image, VK_IMAGE_ASPECT_DEPTH_BIT);
                    slice->subresourceRange.baseArrayLayer = layer;
                    slice->subresourceRange.layerCount = 1;
                    slice->compile(device);
                    mDepth = vsg::ImageInfo::create(array->sampler, slice, array->imageLayout);
                }
                else
                {
                    mColor = create(false);
                    if (mode != DepthPass::None)
                        mDepth = create(true);
                }
                auto color = vsg::defaultColorAttachment(format);
                auto depth = vsg::defaultDepthAttachment(VK_FORMAT_D32_SFLOAT);
                depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                color.finalLayout = depth.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                if (mode == DepthPass::Cache)
                    depth.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                if (mode == DepthPass::Overlay)
                {
                    depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                    depth.initialLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                }
                vsg::SubpassDescription pass{};
                vsg::RenderPass::Attachments attachments;
                vsg::ImageViews images;
                if (!depthOnly)
                {
                    attachments.push_back(color);
                    images.push_back(mColor->imageView);
                    pass.colorAttachments.push_back({ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL });
                }
                if (mDepth)
                {
                    attachments.push_back(depth);
                    images.push_back(mDepth->imageView);
                    pass.depthStencilAttachments.push_back(
                        { depthOnly ? 0u : 1u, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL });
                }
                vsg::SubpassDependency reuse{}, ready{};
                reuse.srcSubpass = ready.dstSubpass = VK_SUBPASS_EXTERNAL;
                reuse.dstSubpass = ready.srcSubpass = 0;
                reuse.srcStageMask = ready.dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                reuse.dstStageMask = ready.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                    | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                reuse.srcAccessMask = ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                reuse.dstAccessMask = ready.srcAccessMask
                    = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                if (mode == DepthPass::Cache)
                {
                    reuse.srcStageMask = ready.dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
                    reuse.srcAccessMask = ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                }
                if (mode == DepthPass::Overlay)
                {
                    reuse.srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
                    reuse.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    reuse.dstAccessMask |= VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
                }
                auto renderPass = vsg::RenderPass::create(device, attachments, vsg::RenderPass::Subpasses{ pass },
                    vsg::RenderPass::Dependencies{ reuse, ready });
                mGraph->framebuffer = vsg::Framebuffer::create(renderPass, images, w, h, 1);
                mGraph->renderArea = { { 0, 0 }, { w, h } };
                mGraph->windowResizeHandler = {};
                mGraph->clearValues.resize(images.size());
                if (mDepth)
                    mGraph->clearValues.back().depthStencil = { 0, 0 };
            }
        };

        // Always visit the fixed geometry during compilation. Only the recording
        // traversal can skip it. Seed a separate attachment so moving casters
        // can never leave their old silhouettes in the cache.
        struct ShadowSeed final : vsg::Inherit<vsg::Group, ShadowSeed>
        {
            Image mSource, mTarget;
            unsigned mLayer;
            std::shared_ptr<bool> mDirty;

            void traverse(vsg::RecordTraversal& visitor) const override
            {
                if (std::exchange(*mDirty, false))
                    vsg::Group::traverse(visitor);
                auto& cmd = *visitor.getCommandBuffer();
                const auto& from = *mSource->imageView->image;
                const auto to = mTarget->imageView->image->vk(cmd.deviceID);
                VkImageMemoryBarrier reset{};
                reset.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                reset.srcQueueFamilyIndex = reset.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                reset.image = to;
                reset.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, mLayer, 1 };
                reset.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                reset.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                reset.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                reset.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd.vk(),
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
                        | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &reset);
                VkImageCopy region{};
                region.srcSubresource = region.dstSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, mLayer, 1 };
                region.extent = from.extent;
                vkCmdCopyImage(cmd.vk(), from.vk(cmd.deviceID), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            }
        };

        // Snapshot the previous world before its attachments are reused. The history
        // never contains menus, HUD, bloom or user post-processing.
        struct History final : vsg::Inherit<vsg::Command, History>
        {
            struct Pair
            {
                Image mCurrent, mPrevious;
                VkImageAspectFlags mAspect;
            };
            Pair mColor, mDepth;
            mutable bool mFirst = true;

            History(vsg::Device* device, const Target& world)
            {
                const auto pair = [device](Image source, VkImageAspectFlags aspect) {
                    const auto& original = *source->imageView->image;
                    auto image = vsg::Image::create();
                    image->imageType = VK_IMAGE_TYPE_2D;
                    image->format = original.format;
                    image->extent = original.extent;
                    image->mipLevels = image->arrayLayers = 1;
                    image->usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                    auto view = vsg::createImageView(device, image, aspect);
                    return Pair{ source,
                        vsg::ImageInfo::create(source->sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL),
                        aspect };
                };
                mColor = pair(world.mColor, VK_IMAGE_ASPECT_COLOR_BIT);
                if (world.mDepth)
                    mDepth = pair(world.mDepth, VK_IMAGE_ASPECT_DEPTH_BIT);
            }

            void record(vsg::CommandBuffer& cmd) const override
            {
                constexpr auto sample = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                constexpr auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                constexpr auto shader = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
                constexpr auto copy = VK_PIPELINE_STAGE_TRANSFER_BIT;
                constexpr auto writes = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
                    | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
                const auto snapshot = [&](const Pair& pair) {
                    const auto& current = *pair.mCurrent->imageView->image;
                    const auto from = current.vk(cmd.deviceID);
                    const auto to = pair.mPrevious->imageView->image->vk(cmd.deviceID);
                    const auto transition = [&](VkImage image, VkImageLayout oldLayout, VkImageLayout newLayout,
                                                VkPipelineStageFlags before, VkPipelineStageFlags after,
                                                VkAccessFlags read, VkAccessFlags write) {
                        VkImageMemoryBarrier barrier{};
                        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                        barrier.image = image;
                        barrier.subresourceRange = { pair.mAspect, 0, 1, 0, 1 };
                        barrier.oldLayout = oldLayout;
                        barrier.newLayout = newLayout;
                        barrier.srcAccessMask = read;
                        barrier.dstAccessMask = write;
                        vkCmdPipelineBarrier(cmd.vk(), before, after, 0, 0, nullptr, 0, nullptr, 1, &barrier);
                    };
                    if (mFirst)
                    {
                        transition(to, VK_IMAGE_LAYOUT_UNDEFINED, sample, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, shader, 0,
                            VK_ACCESS_SHADER_READ_BIT);
                        return;
                    }
                    transition(from, sample, src, shader | writes, copy,
                        VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
                            | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_ACCESS_TRANSFER_READ_BIT);
                    transition(to, sample, dst, shader, copy, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
                    VkImageCopy region{};
                    region.srcSubresource = region.dstSubresource = { pair.mAspect, 0, 0, 1 };
                    region.extent = current.extent;
                    vkCmdCopyImage(cmd.vk(), from, src, to, dst, 1, &region);
                    transition(to, dst, sample, copy, shader, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
                    transition(from, src, sample, copy, writes, VK_ACCESS_TRANSFER_READ_BIT,
                        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
                };
                snapshot(mColor);
                if (mDepth.mCurrent)
                    snapshot(mDepth);
                mFirst = false;
            }
        };

        enum class CompositeStage
        {
            Combined,
            Water,
            Post,
            Copy,
            BloomExtract,
            BloomDown,
            BloomUp,
            Temporal,
            Froxels,
            Integrate,
            Meter,
            Probe,
            Trace,
            Emitters,
            Clouds,
            ScatterGrid,
            ScatterIntegrate
        };

        vsg::ref_ptr<vsg::StateGroup> composite(const vsg::Descriptors& descriptors, CompositeStage stage, const EffectProgram* program = nullptr)
        {
            vsg::DescriptorSetLayoutBindings bindings;
            for (const auto& d : descriptors)
                bindings.push_back({ d->dstBinding, d->descriptorType, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr });
            auto layout = vsg::PipelineLayout::create(
                vsg::DescriptorSetLayouts{ environmentLayout(), vsg::DescriptorSetLayout::create(bindings) },
                vsg::PushConstantRanges{ { VK_SHADER_STAGE_VERTEX_BIT, 0, 128 } });
            auto stages = vsg::ShaderStages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                                 vsg::ShaderModule::SPIRV(
                                                     std::begin(composite_vert), std::end(composite_vert))),
                vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                    program ? program->mCode
                        : stage == CompositeStage::Clouds
                        ? vsg::ShaderModule::SPIRV(std::begin(clouds_frag), std::end(clouds_frag))
                        : vsg::ShaderModule::SPIRV(std::begin(composite_frag), std::end(composite_frag))) };
            if (!program && stage != CompositeStage::Clouds)
                stages.back()->specializationConstants[0] = vsg::intValue::create(static_cast<int>(stage));
            auto raster = vsg::RasterizationState::create();
            raster->cullMode = VK_CULL_MODE_NONE;
            auto depth = vsg::DepthStencilState::create();
            depth->depthCompareOp = VK_COMPARE_OP_ALWAYS;
            depth->depthTestEnable = stage == CompositeStage::Water || stage == CompositeStage::Temporal;
            depth->depthWriteEnable = depth->depthTestEnable;
            auto states
                = vsg::GraphicsPipelineStates{ vsg::VertexInputState::create(), vsg::InputAssemblyState::create(),
                      raster, vsg::MultisampleState::create(), vsg::ColorBlendState::create(), depth };
            auto state = vsg::StateGroup::create();
            state->add(vsg::BindGraphicsPipeline::create(vsg::GraphicsPipeline::create(layout, stages, states)));
            state->add(vsg::BindDescriptorSet::create(VK_PIPELINE_BIND_POINT_GRAPHICS, layout.get(), 1, descriptors));
            state->addChild(vsg::Draw::create(3, 1, 0, 0));
            return state;
        }

        vsg::ref_ptr<vsg::Camera> secondary(unsigned size)
        {
            return vsg::Camera::create(
                Projection::create(), vsg::LookAt::create(), vsg::ViewportState::create(0, 0, size, size));
        }

        // A unit wave normal displaces the sample by at most 10% of the view.
        // Reserve four more texels for rough reflections and one for filtering.
        constexpr double waveOffset = .1;
        constexpr unsigned mirrorBorder = 5;

        // The composite reconstructs a world ray from UV. Its vertical
        // component is affine, so extrema of the visible water footprint
        // occur at corners and at the intersections with the four edges.
        VkRect2D waterRegion(const vsg::dmat4& inverse, const vsg::dmat4& projection, double height, unsigned size,
            double scale, const vsg::dvec2& jitter)
        {
            const double dz = height - inverse[3].z;
            if (std::abs(dz) < .01 || std::getenv("NUMIDIUM_VSG_FULL_REFLECTION"))
                return { { 0, 0 }, { size, size } };
            auto depth = [&](const vsg::dvec2& uv) {
                const double x = (2 * uv.x - 1 + projection[2][0]) / projection[0][0];
                const double y = (2 * uv.y - 1 + projection[2][1]) / projection[1][1];
                const double z = x * inverse[0].z + y * inverse[1].z - inverse[2].z;
                return projection[3][2] * z / dz - projection[2][2];
            };
            vsg::dvec2 lo(1, 1), hi(0, 0);
            auto include = [&](vsg::dvec2 p) {
                p.x = 1 - p.x;
                p = (p - vsg::dvec2(.5, .5)) * scale + vsg::dvec2(.5, .5);
                for (unsigned i = 0; i < 2; ++i)
                {
                    lo[i] = std::min(lo[i], p[i]);
                    hi[i] = std::max(hi[i], p[i]);
                }
            };
            constexpr double lower = -1e-6, upper = 1.000001;
            const vsg::dvec2 corners[] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
            for (unsigned i = 0; i < 4; ++i)
            {
                const auto a = corners[i] - jitter, b = corners[(i + 1) % 4] - jitter;
                const double from = depth(a), to = depth(b);
                if (from >= lower && from <= upper)
                    include(a);
                for (double limit : { lower, upper })
                    if ((from < limit) != (to < limit))
                        include(a + (b - a) * ((limit - from) / (to - from)));
            }
            if (hi.x < lo.x)
                return {};
            const double margin = waveOffset * scale * size + mirrorBorder;
            const int x = std::max(0, int(std::floor(lo.x * size - margin)));
            const int y = std::max(0, int(std::floor(lo.y * size - margin)));
            return { { x, y },
                { std::min(size, unsigned(std::ceil(hi.x * size + margin))) - x,
                    std::min(size, unsigned(std::ceil(hi.y * size + margin))) - y } };
        }

        // Retain the full attachment and its texel grid. Resize only the
        // rendering region. Compilation and resource visitors always see the
        // complete view, even when the player is looking away from the source.
        struct RegionPass final : vsg::Inherit<vsg::Group, RegionPass>
        {
            vsg::ref_ptr<vsg::ViewportState> mRegion;
            mutable bool mNeedsClear = false;

            void traverse(vsg::RecordTraversal& visitor) const override
            {
                // A first clear establishes the sampled image layout even when
                // the first frame has an empty region.
                if (std::exchange(mNeedsClear, false) || mRegion->scissors.front().extent.width)
                    vsg::Group::traverse(visitor);
            }
        };

        void mirrorCamera(vsg::Camera& camera, const vsg::LookAt& main, double height, vsg::dmat4 projection,
            const VkRect2D& region, unsigned size, double scale)
        {
            auto& look = static_cast<vsg::LookAt&>(*camera.viewMatrix);
            look.eye = main.eye;
            look.center = main.center;
            look.up = main.up;
            look.eye.z = 2 * height - look.eye.z;
            look.center.z = 2 * height - look.center.z;
            look.up.z = -look.up.z;
            // Reflecting the basis reverses handedness. LookAt rebuilds the
            // horizontal axis, so the sampling pass flips U to compensate.
            projection[2][0] *= -1;
            // Widen the complete frustum, including any off-axis shift, before
            // choosing the far corner for the oblique clip plane.
            for (unsigned i = 0; i < 4; ++i)
            {
                projection[i].x *= scale;
                projection[i].y *= scale;
            }
            // Replace the reverse-Z near plane with the water surface. Points
            // below the surface fail z <= w even for triangles crossing it.
            const auto plane = vsg::transpose(vsg::inverse(look.transform())) * vsg::dvec4(0, 0, 1, -height);
            const auto corner
                = vsg::inverse(projection) * vsg::dvec4(plane.x < 0 ? -1. : 1., plane.y > 0 ? -1. : 1., 0., 1.);
            const double denom = vsg::dot(plane.xyz, corner.xyz) + plane.w * corner.w;
            if (denom > 1e-6)
                for (unsigned i = 0; i < 4; ++i)
                    projection[i][2] = projection[i][3] - plane[i] / denom;
            // Crop after installing the oblique plane. Mapping this tighter
            // frustum into the matching sub-viewport preserves the original UVs.
            if (region.extent.width)
                for (unsigned column = 0; column < 4; ++column)
                {
                    auto& p = projection[column];
                    p.x = ((p.x + p.w) * size - 2. * region.offset.x * p.w) / region.extent.width - p.w;
                    p.y = ((p.y + p.w) * size - 2. * region.offset.y * p.w) / region.extent.height - p.w;
                }
            static_cast<Projection&>(*camera.projectionMatrix).mMatrix = projection;
        }

        vsg::dmat4 shadowCamera(vsg::Camera& camera, const vsg::dvec3& eye, vsg::dvec3 sun, double radius, double reach,
            unsigned resolution)
        {
            if (vsg::length(sun) < 1e-6)
                sun = { 0., 0., 1. };
            sun = vsg::normalize(sun);
            auto& look = static_cast<vsg::LookAt&>(*camera.viewMatrix);
            auto right
                = vsg::normalize(vsg::cross(sun, std::abs(sun.z) > .96 ? vsg::dvec3(0, 1, 0) : vsg::dvec3(0, 0, 1)));
            look.up = vsg::cross(right, sun);
            // Snap the light-space origin to whole texels to avoid shimmer.
            const double pitch = 2 * radius / resolution;
            look.center = eye;
            for (const auto& axis : { right, look.up })
            {
                const double pos = vsg::dot(eye, axis);
                look.center += axis * (std::round(pos / pitch) * pitch - pos);
            }
            look.eye = look.center + sun * reach;
            const auto projection
                = vsg::Orthographic::create(-radius, radius, -radius, radius, 1., reach * 2)->transform();
            static_cast<Projection&>(*camera.projectionMatrix).mMatrix = projection;
            return projection * look.transform();
        }

        // Bound each slice by a sphere so rotating the camera cannot change
        // its texel scale. Extend towards the light to include off-screen casters.
        void fitCascades(const std::vector<vsg::ref_ptr<vsg::Camera>>& cameras, vsg::vec4Array& data,
            const vsg::dmat4& inverse, const vsg::dmat4& projection, vsg::dvec3 sun, unsigned resolution,
            double nearPlane, double farPlane, AuxiliaryViews* culling, auto* cache, double time)
        {
            const auto& settings = Settings::shadows();
            const double limit = settings.mMaximumShadowMapDistance;
            const double distance = limit > 0 ? std::clamp(limit, nearPlane, farPlane) : farPlane;

            // Quantize the off-centre guard band to keep subpixel temporal jitter
            // from changing the shadow texel scale each frame.
            const auto guard = [](double offset) { return 1 + std::ceil(std::abs(offset) * 64) / 64; };
            const double x = guard(projection[2][0]) / std::abs(projection[0][0]);
            const double y = guard(projection[2][1]) / std::abs(projection[1][1]);
            const double reach = std::max(64., 2 * distance * std::sqrt(1 + x * x + y * y));
            data[3] = vsg::vec4(float(cameras.size()), float(limit), float(limit * settings.mShadowFadeStart.get()),
                settings.mNormalOffsetDistance.get());
            double start = nearPlane;
            for (size_t i = 0; i < cameras.size(); ++i)
            {
                const double fraction = double(i + 1) / cameras.size();
                const double uniform = std::lerp(nearPlane, distance, fraction);
                const double logarithmic = nearPlane * std::pow(distance / nearPlane, fraction);
                const double split = std::lerp(uniform, logarithmic, settings.mSplitPointUniformLogarithmicRatio.get())
                    + settings.mSplitPointBias.get();
                const double end = i + 1 == cameras.size() ? distance : std::clamp(split, start, distance);
                const double mid = (start + end) * .5;
                const auto center = (inverse * vsg::dvec4(0., 0., -mid, 1.)).xyz;
                const double radius = std::ceil(1.06 * std::hypot(end * x, end * y, end - mid));
                vsg::dmat4 worldClip;
                if (cache)
                {
                    auto& layer = cache->mLayers[i];
                    // Follow every change of sunlight in the nearest slice. More distant slices
                    // may reuse sub-texel motion briefly, even at a very slow time scale.
                    // A stationary sun has no expiry. Keep depth and its matrix together.
                    const double age = time - layer.mUpdated;
                    const double interval = i == 1 ? 1. / 30. : 1. / 20.;
                    const bool sameLight = layer.mSun == sun
                        || (i > 0 && age >= 0 && age < interval && vsg::length(layer.mSun - sun) <= .5 / resolution);
                    // The slice sphere includes a 6% guard. Leave a margin for filtering.
                    const bool hit = !layer.mDirty && layer.mRadius == radius && layer.mReach == reach
                        && vsg::length(layer.mCenter - center) <= .04 * radius && sameLight;
                    if (!hit)
                    {
                        layer.mDirty = true;
                        layer.mRadius = radius;
                        layer.mReach = reach;
                        layer.mCenter = center;
                        layer.mSun = sun;
                        layer.mUpdated = time;
                        layer.mClip = shadowCamera(*cameras[i], center, sun, radius, reach, resolution);
                    }
                    worldClip = layer.mClip;
                    cache->mHits += hit;
                    cache->mNearHits += hit && i == 0;
                    ++cache->mRequests;
                }
                else
                    worldClip = shadowCamera(*cameras[i], center, sun, radius, reach, resolution);
                if (culling)
                    culling->mCascades[i] = vsg::mat4(worldClip);
                const auto clip = worldClip * inverse;
                for (unsigned col = 0; col < 4; ++col)
                    data[8 + i * 4 + col] = vsg::vec4(clip[col]);
                start = end;
            }
        }

        void postSettings(vsg::vec4Array& data)
        {
            data[11] = vsg::vec4{ 1, 1, 0, 0 };
            if (!Settings::postProcessing().mEnabled)
                return;
            for (const auto& name : Settings::postProcessing().mChain.get())
            {
                auto& settings = Settings::ShaderManager::get();
                const auto value = [&](const char* uniform, float fallback) {
                    if (settings.getRoot().IsNull())
                        return fallback;
                    return settings.getValue<float>(name, uniform).value_or(fallback);
                };
                if (name == "adjustments")
                {
                    data[11].x = std::max(.01f, value("uGamma", 1));
                    data[11].y = value("uContrast", 1);
                }
                else if (name == "debug")
                    data[11].z
                        = (settings.getRoot().IsNull() || settings.getValue<bool>(name, "uDisplayDepth").value_or(true))
                        ? value("uDepthFactor", 1)
                        : 0;
                else
                {
                    static std::set<std::string> reported;
                    if (reported.insert(name).second)
                        Log(Debug::Warning) << "VSG skipped unsupported post-processing technique " << name;
                }
            }
        }
    }

    vsg::ref_ptr<vsg::Group> unshadowedView(vsg::ref_ptr<vsg::Node> scene)
    {
        return litView(scene, viewData());
    }

    void VsgEffects::prepareSpotlights(
        std::span<const Render::ViewLight> lights, float strength, const vsg::dmat4& inverse)
    {
        if (strength <= 0)
            return;
        auto& view = *mViewData;
        for (size_t i = 0; i < lights.size(); ++i)
        {
            const auto& light = lights[i];
            const auto* rule = light.mSpot;
            if (!rule)
                continue;
            const auto& axis = light.mDirection;
            const float base = 1.f - strength;
            const float power = rule->mIntensity * strength;
            view[coneOffset + 2 * i] = vsg::vec4(axis.x, axis.y, axis.z, rule->mOuterCos);
            view[coneOffset + 2 * i + 1] = vsg::vec4(rule->mInnerCos, base + power * rule->mSpill, base + power, 0);
        }
        // Prefer the nearest eligible lights. A zero layer token leaves the
        // cone intact when the shadow budget is exhausted.
        for (unsigned slot = 0; slot < mConfig.mSpotShadows; ++slot)
        {
            size_t best = lights.size();
            float distance = std::numeric_limits<float>::max();
            for (size_t i = 0; i < lights.size(); ++i)
            {
                const auto& light = lights[i];
                if (!light.mSpot || !light.mSpot->mCastShadows || view[coneOffset + 2 * i + 1].w != 0)
                    continue;
                const float d = glm::dot(light.mPosition, light.mPosition);
                if (d < distance)
                {
                    distance = d;
                    best = i;
                }
            }
            auto& spot = *mSpotCameras[slot];
            const bool active = best != lights.size();
            spot.viewportState->scissors.front().extent.width = active ? mConfig.mShadow : 0;
            if (!active)
                continue;
            const auto& light = lights[best];
            const auto& p = light.mPosition;
            const auto& axis = light.mDirection;
            auto& pose = static_cast<vsg::LookAt&>(*spot.viewMatrix);
            pose.eye = (inverse * vsg::dvec4(p.x, p.y, p.z, 1.)).xyz;
            const vsg::dvec3 forward = (inverse * vsg::dvec4(axis.x, axis.y, axis.z, 0.)).xyz;
            pose.center = pose.eye + forward;
            pose.up = std::abs(forward.z) > .96 ? vsg::dvec3(0, 1, 0) : vsg::dvec3(0, 0, 1);
            // Skip the emitter housing around the source.
            const double radius = light.mRadius;
            const auto lens = vsg::perspective(
                2. * std::acos(double(light.mSpot->mOuterCos)), 1., std::min(24., radius * .12), radius);
            static_cast<Projection&>(*spot.projectionMatrix).mMatrix = lens;
            const auto clip = lens * pose.transform();
            const unsigned layer = mConfig.mCascades + unsigned(mConfig.mRain) + slot;
            mAuxiliary.mCascades[layer] = vsg::mat4(clip);
            const auto eyeClip = clip * inverse;
            for (unsigned i = 0; i < 4; ++i)
                view[8 + 4 * layer + i] = vsg::vec4(eyeClip[i]);
            view[coneOffset + 2 * best + 1].w = float(layer + 1);
        }
    }

    bool VsgEffects::prepare(VkExtent2D extent, vsg::Camera& camera, const vsg::dvec3& lightDirection,
        const VsgExterior* exterior, const Render::LightingProfile& profile, bool separateDepth,
        const EffectChain& effects, double time, const vsg::dvec3& jitter, std::span<const Render::ViewLight> lights,
        bool shadowSpots)
    {
        Configuration config;
        // Keep world depth in the scene target. The window depth attachment is
        // reserved for the view model, even with post-processing disabled.
        config.mSeparateDepth = separateDepth;
        config.mHdr = profile.mExposure > 0;
        if (config.mHdr
            && (profile.mReflections > 0 || profile.mIndirectLight > 0 || profile.mReflectionProbe > 0
                || profile.mIrradiance > 0))
        {
            config.mTraceQuality = profile.mTraceQuality;
            config.mDiffuseBounce = config.mTraceQuality && profile.mIndirectLight > 0;
            config.mProbe = config.mTraceQuality && (profile.mReflectionProbe > 0 || profile.mIrradiance > 0);
        }
        config.mBloom = config.mHdr && profile.mBloom > 0;
        config.mOutputWidth = extent.width;
        config.mOutputHeight = extent.height;
        const double scale = Settings::video().mRenderScale;
        config.mWidth = std::max(1u, static_cast<unsigned>(std::round(extent.width * scale)));
        config.mHeight = std::max(1u, static_cast<unsigned>(std::round(extent.height * scale)));
        config.mAccumulate = profile.mTemporalAA > 0;
        config.mTemporal = config.mAccumulate || Settings::video().mTemporalAntialiasing;
        const bool upscale = config.mWidth < extent.width || config.mHeight < extent.height;
        config.mDetailFilter = profile.mSharpness > 0 || profile.mEdgeSmoothing > 0 || (upscale && config.mAccumulate);
        camera.viewportState->set(0, 0, config.mWidth, config.mHeight);
        config.mWater = exterior && exterior->surfaceMap();
        const auto& water = Settings::water();
        const auto& shadows = Settings::shadows();
        for (const auto& pass : effects)
            config.mPrograms.push_back(pass.mProgram);
        config.mPost = (!config.mHdr && !config.mSeparateDepth && profile.mMonochromeTint) || !effects.empty()
            || (Settings::postProcessing().mEnabled && !Settings::postProcessing().mChain.get().empty());
        // Keep attachments across surface crossings. An empty mirror region skips
        // recording underwater, and the fog uniform disables sky sampling.
        const bool underwater = exterior && (*exterior->water())[3].z != 0;
        const bool shaderWater = profile.mReflectionDetail >= 0;
        if (config.mWater && (water.mShader || shaderWater))
        {
            config.mDetail = shaderWater ? profile.mReflectionDetail : water.mReflectionDetail.get();
            if (config.mDetail > 0)
            {
                config.mReflection = std::clamp(water.mRttSize.get(), 1, 4096);
                const unsigned padding
                    = static_cast<unsigned>(std::ceil(waveOffset * config.mReflection)) + mirrorBorder;
                config.mReflectionExtent = std::min(4096u, config.mReflection + 2 * padding);
            }
        }
        const bool outside = exterior && exterior->hasTerrain();
        if (shadows.mEnableShadows && (outside || shadows.mEnableIndoorShadows))
        {
            config.mTerrain = outside && shadows.mTerrainShadows;
            config.mActors = shadows.mActorShadows;
            config.mPlayer = shadows.mPlayerShadows;
            // Closed interior shells would occlude the entire scene in a directional shadow map.
            config.mObjects = outside && shadows.mObjectShadows;
            if (config.mTerrain || config.mActors || config.mObjects || config.mPlayer)
            {
                config.mShadow = std::clamp(shadows.mShadowMapResolution.get(), 64, 4096);
                config.mCascades = std::min<unsigned>(shadows.mNumberOfShadowMaps.get(), maxCascades);
                config.mSlope = shadows.mPolygonOffsetFactor;
                config.mBias = shadows.mPolygonOffsetUnits;
                config.mCullFront = shadows.mUseFrontFaceCulling;
            }
        }
        const auto& fog = Settings::fog();
        const bool skyVisible = exterior && !exterior->sky()->children.empty();
        const bool outdoors = skyVisible && config.mHdr;
        config.mRain = outside && outdoors && profile.mWetness > .001f;
        if (config.mRain)
        {
            // Share the depth array and indirect draw slots with directional shadows.
            if (!config.mShadow)
                config.mShadow = 768;
            config.mCascades = std::min<unsigned>(config.mCascades, maxCascades - 1);
        }
        // Reserve spare layers only. Camera visibility changes must never resize
        // the array, invalidate the directional cache or evict a rain map.
        if (shadowSpots && profile.mSpotlights > 0 && shadows.mEnableShadows
            && (outside || shadows.mEnableIndoorShadows) && shadows.mObjectShadows)
        {
            config.mSpotShadows
                = std::min<unsigned>(profile.mSpotShadowCount, maxCascades - config.mCascades - unsigned(config.mRain));
            if (config.mSpotShadows && !config.mShadow)
                config.mShadow = 768;
        }
        config.mMeter = config.mHdr
            && (profile.mEyeAdaptation > 0 || (outdoors && (profile.mSunGlare > 0 || profile.mLensFlare > 0)));
        // Keep the graph stable while weather, moon visibility and water crossings change.
        config.mScatter = config.mHdr && profile.mVolumeQuality > 0
            && (profile.mLocalScattering > 0 || (profile.mLightVolumes > 0 && profile.mVolumeCount)
                || (!outdoors && profile.mInteriorScattering > 0)
                || (outdoors
                    && (profile.mGroundMist > 0 || profile.mMoonShafts > 0
                        || (config.mWater && (profile.mRiverMist > 0 || profile.mUnderwaterShafts > 0)))));
        config.mSunVolume
            = outdoors && profile.mVolumeQuality > 0 && (profile.mVolumetricFog > 0 || profile.mSunShafts > 0);
        if (config.mScatter || config.mSunVolume)
            config.mVolumeQuality = profile.mVolumeQuality;
        if (outdoors)
        {
            if (profile.mCloudQuality || profile.mCloudShadows > 0)
                config.mCloudSize = 192 + 224 * profile.mCloudQuality;
        }
        if (fog.mSkyBlending && skyVisible)
        {
            const auto size = fog.mSkyRttResolution.get();
            config.mSkyWidth = static_cast<unsigned>(std::clamp(size.x, 1.f, 4096.f));
            config.mSkyHeight = static_cast<unsigned>(std::clamp(size.y, 1.f, 4096.f));
        }
        const auto* surface = config.mWater ? exterior->surfaceMap().get() : nullptr;
        const bool changed = config != mConfig || mBoundSurface != surface;
        mBoundSurface = surface;
        mConfig = config;
        if (changed)
        {
            mReflection = config.mReflection ? secondary(config.mReflectionExtent) : nullptr;
            // Bound additional D32 memory to 64 MiB, including all layers.
            const bool cache = config.mCascades && (config.mObjects || config.mTerrain)
                && uint64_t(config.mShadow) * config.mShadow * config.mCascades * 4 <= 64ull * 1024 * 1024
                && !std::getenv("NUMIDIUM_VSG_UNCACHED_SHADOWS");
            mCache = cache ? std::make_shared<ShadowCache>() : nullptr;
            mRainCamera = config.mRain ? secondary(config.mShadow) : nullptr;
            mSpotCameras.clear();
            for (unsigned i = 0; i < config.mSpotShadows; ++i)
                mSpotCameras.push_back(secondary(config.mShadow));
            mCascades.clear();
            for (unsigned i = 0; i < config.mCascades; ++i)
                mCascades.push_back(secondary(config.mShadow));
            mViewData = viewData();
            mMirrorData = viewData();
            mForegroundData = config.mWater ? viewData() : nullptr;
            if (mForegroundData)
                mForegroundData->properties.dataVariance = vsg::DYNAMIC_DATA;
            mViewData->properties.dataVariance = mMirrorData->properties.dataVariance = vsg::DYNAMIC_DATA;
            mParameters.clear();
            for (size_t i = 0; i < effects.size(); ++i)
            {
                auto params = vsg::vec4Array::create(5u, vsg::vec4{});
                params->properties.dataVariance = vsg::DYNAMIC_DATA;
                mParameters.push_back(params);
            }
            mData = vsg::vec4Array::create(
                37u + 3 * Render::LightingProfile::maxVolumes + std::tuple_size_v<VsgExterior::MistGrid>);
            mData->properties.dataVariance = vsg::DYNAMIC_DATA;
        }
        const float height = config.mWater ? (*exterior->water())[3].x : 0;
        mAuxiliary = {};
        const auto& look = static_cast<const vsg::LookAt&>(*camera.viewMatrix);
        const auto viewMatrix = look.transform();
        const auto inverse = vsg::inverse(viewMatrix);
        const auto projection = camera.projectionMatrix->transform();
        // Only scene rasterization uses the subpixel offset. The accumulated
        // image and mirror both live on stable grids, including off-axis views.
        const auto stable = config.mAccumulate ? vsg::translate(-jitter) * projection : projection;
        const auto& perspective = static_cast<const vsg::Perspective&>(*camera.projectionMatrix);
        const float farPlane = static_cast<float>(perspective.farDistance);
        auto& view = *mViewData;
        view[0] = vsg::vec4(float(fog.mRadialFog || fog.mExponentialFog), float(fog.mExponentialFog.get()), farPlane,
            config.mSkyWidth && !underwater ? farPlane * fog.mSkyBlendingStart.get() : -1.f);
        view[1] = vsg::vec4(vsg::dvec4(inverse[0].z, inverse[1].z, inverse[2].z, look.eye.z - height));
        view[2] = vsg::vec4(1.f / config.mWidth, 1.f / config.mHeight, float(config.mWater), 0);
        view[3] = vsg::vec4{};
        constexpr unsigned lighting = 8 + 4 * maxCascades;
        view[lighting] = vsg::vec4(float(Settings::shaders().mClampLighting.get()), config.mWater ? -1.f : 0.f,
            profile.mExposure, profile.mShadowSoftness);
        const auto sun = exterior ? exterior->sunScattering() : vsg::vec4{};
        const auto direction = viewMatrix * vsg::dvec4(vsg::dvec3(sun.xyz), 0.);
        view[lighting + 1] = vsg::vec4(vsg::vec3(direction.xyz), sun.w);
        view[lighting + 2] = exterior ? exterior->skyLight() : vsg::vec4{};
        view[lighting + 3]
            = vsg::vec4(profile.mBounceLight, profile.mSpecularResponse, profile.mEmissiveBoost, profile.mPenumbra);
        view[lighting + 4] = skyVisible && !underwater
            ? vsg::vec4(profile.mAerialPerspective, profile.mHeightFog, static_cast<float>(look.eye.z), 0)
            : vsg::vec4{};
        view[lighting + 4].w = outdoors && !underwater ? profile.mAirScattering : 0.f;
        view[lighting + 5] = vsg::vec4(config.mCloudSize && !underwater ? profile.mCloudShadows : 0.f,
            profile.mCloudAltitude - float(look.eye.z), 0.f, 0.f);
        for (unsigned i = 0; i < 3; ++i)
            view[lighting + 6 + i] = vsg::vec4(inverse[i]);
        view[lighting + 9] = vsg::vec4(
            config.mRain ? profile.mWetness : 0.f, profile.mPuddles, profile.mMaterialResponse, profile.mParallax);
        view[lighting + 10] = vsg::vec4(
            profile.mLeafTransmission, profile.mFoliageLight, profile.mReflections, profile.mReflectionProbe);
        view[lighting + 11] = vsg::vec4(vsg::vec3(look.eye), config.mRain ? float(config.mCascades) : -1.f);
        const bool air = outdoors && !underwater;
        view[lighting + 12] = air
            ? vsg::vec4(profile.mTwilight, profile.mTwilightWarmth, profile.mNightDarkness, profile.mCloudRim)
            : vsg::vec4{};
        view[lighting + 13] = air
            ? vsg::vec4(profile.mLocalLightBoost, profile.mShaftContrast, profile.mSplitTone, profile.mAdaptationLimit)
            : vsg::vec4(0.f, 0.f, 0.f, 1.9f);
        view[lighting + 14] = vsg::vec4{};
        if (air && profile.mMoonlight > 0)
        {
            const auto moon = exterior->moonlight();
            const auto axis = viewMatrix * vsg::dvec4(vsg::dvec3(moon.xyz), 0.);
            view[lighting + 14] = vsg::vec4(vsg::vec3(axis.xyz), moon.w * profile.mMoonlight);
        }
        prepareSpotlights(lights, profile.mSpotlights, inverse);
        if (mRainCamera)
        {
            const auto clip = shadowCamera(*mRainCamera, look.eye, { 0., 0., 1. }, 3000., 12000., config.mShadow);
            mAuxiliary.mCascades[config.mCascades] = vsg::mat4(clip);
            const auto eyeClip = clip * inverse;
            for (unsigned i = 0; i < 4; ++i)
                view[8 + 4 * config.mCascades + i] = vsg::vec4(eyeClip[i]);
        }
        if (config.mCascades)
        {
            fitCascades(mCascades, view, inverse, projection, lightDirection, config.mShadow,
                perspective.nearDistance, perspective.farDistance, config.mObjects ? &mAuxiliary : nullptr, mCache.get(),
                time);
            if (mCache && mCache->mRequests >= 120 * config.mCascades)
            {
                if (std::getenv("NUMIDIUM_VSG_PROFILE"))
                    Log(Debug::Info) << "VSG cached cascades: " << mCache->mHits << " of " << mCache->mRequests
                                     << ", nearest: " << mCache->mNearHits << " of 120";
                mCache->mHits = mCache->mRequests = mCache->mNearHits = 0;
            }
        }
        view.dirty();
        if (!config.offscreen())
            return changed;
        auto& data = *mData;
        const auto& tint = profile.mMonochromeTint;
        data[data.size() - 1] = tint ? vsg::vec4(tint->r, tint->g, tint->b, 1.f) : vsg::vec4{};
        const auto rasterOffset = config.mAccumulate ? vsg::dvec2(jitter.x * .5, jitter.y * .5) : vsg::dvec2{};
        double mirrorScale = 0;
        if (mReflection)
        {
            // Preserve the requested texel density unless the padded image hits
            // the allocation limit. The full sampling footprint must still fit.
            const unsigned size = config.mReflectionExtent;
            mirrorScale = std::min<double>(config.mReflection, (size - 2 * mirrorBorder) / (1 + 2 * waveOffset)) / size;
            const auto area
                = underwater ? VkRect2D{} : waterRegion(inverse, stable, height, size, mirrorScale, rasterOffset);
            // VSG pushes the camera's dynamic viewport when entering a View.
            // Set it on the camera so it also applies to bins and recompiled branches.
            mReflection->viewportState->set(area.offset.x, area.offset.y, area.extent.width, area.extent.height);
            mirrorCamera(*mReflection, look, height, stable, area, size, mirrorScale);
            mMirrorSkipped += area.extent.width == 0;
            mMirrorCoverage += double(area.extent.width) * area.extent.height / (size * size);
            if (++mMirrorFrames == 120)
            {
                if (std::getenv("NUMIDIUM_VSG_PROFILE"))
                    Log(Debug::Info) << "VSG mirror: skipped=" << mMirrorSkipped
                                     << " coverage=" << mMirrorCoverage / mMirrorFrames;
                mMirrorSkipped = mMirrorFrames = 0;
                mMirrorCoverage = 0;
            }
            auto& mirror = *mMirrorData;
            std::copy(view.begin(), view.end(), mirror.begin());
            mirror[lighting].y = 0;
            mirror[0].w = -1;
            mirror[2].w = 1;
            const auto transform = viewMatrix * vsg::inverse(mReflection->viewMatrix->transform());
            for (unsigned i = 0; i < 4; ++i)
                mirror[4 + i] = vsg::vec4(transform[i]);
            mirror.dirty();
        }
        if (mForegroundData)
        {
            mAuxiliary.mWaterHeight = height;
            mAuxiliary.mAbove = look.eye.z >= height;
            // Reflections and shadow maps keep their unsplit view of the scene.
            std::copy(view.begin(), view.end(), mForegroundData->begin());
            (*mForegroundData)[lighting].y = 1;
            mForegroundData->dirty();
        }
        const bool hasMirror = mReflection && mReflection->viewportState->scissors.front().extent.width;
        if (hasMirror && config.mDetail >= 2)
            mAuxiliary.mReflection
                = vsg::mat4(mReflection->projectionMatrix->transform() * mReflection->viewMatrix->transform());
        for (unsigned i = 0; i < 4; ++i)
        {
            data[i] = vsg::vec4(inverse[i]);
            data[i + 4] = vsg::vec4(viewMatrix[i]);
        }
        data[8] = vsg::vec4(vsg::dvec4(projection[0][0], projection[1][1], projection[3][2], -projection[2][2]));
        data[9] = vsg::vec4{ float(projection[2][0]), float(projection[2][1]), float(water.mSunlightScattering.get()),
            float(water.mWobblyShores.get()) };
        data[10] = vsg::vec4{ float(config.mWater), hasMirror ? float(mirrorScale) : 0.f,
            float(shaderWater || (water.mShader && water.mRefraction)), float(water.mRainRippleDetail.get()) };
        const auto clip = stable * viewMatrix;
        const auto forward = look.center - look.eye;
        const bool cut = config.mAccumulate
            && (vsg::dot(forward, mPreviousForward) < .85 || std::abs(projection[1][1] - mPreviousScale) > .01);
        mPreviousScale = projection[1][1];
        mPreviousForward = forward;
        const bool valid
            = !cut && !changed && underwater == mPreviousUnderwater && vsg::length(look.eye - mPreviousEye) < 512.;
        const bool reuse = config.mTemporal && valid;
        const auto reprojection = reuse ? mPreviousClip * vsg::inverse(clip) : vsg::dmat4{};
        for (unsigned i = 0; i < 4; ++i)
            data[14 + i] = vsg::vec4(reprojection[i]);
        data[18] = vsg::vec4(float(reuse), float(config.mWidth != extent.width), profile.mAmbientOcclusion,
            config.mCascades && outside ? profile.mContactShadows : 0.f);
        data[19] = vsg::vec4(
            profile.mOcclusionRadius, float(profile.mOcclusionSlices), profile.mContactLength, profile.mTemporalAA);
        data[20] = vsg::vec4(profile.mWaterAbsorption, profile.mWaveStrength, profile.mReflectionBlur,
            underwater ? profile.mUnderwater : 0.f);
        data[21] = vsg::vec4(profile.mEdgeSmoothing, profile.mSharpness, float(upscale), 0);
        data[22] = vsg::vec4(float(rasterOffset.x), float(rasterOffset.y), float(waveOffset), 0.f);
        data[30] = view[lighting + 12];
        const float daylight = air ? exterior->sunVisibility() : 0.f;
        data[23] = vsg::vec4(vsg::vec3(sun.xyz), std::clamp(daylight, 0.f, 1.f));
        const float dt = static_cast<float>(std::clamp(time - mPreviousTime, 0., .25));
        mPreviousTime = time;
        data[24] = vsg::vec4(air ? profile.mSunGlare : 0.f, air ? profile.mLensFlare : 0.f, profile.mEyeAdaptation, dt);
        data[25] = vsg::vec4(air ? profile.mVolumetricFog : 0.f, air ? profile.mSunShafts : 0.f,
            air && config.mSunVolume ? 1.f + 2.f * config.mVolumeQuality : 0.f, float(valid));
        const bool submerged = underwater && config.mWater;
        data[31] = vsg::vec4(profile.mLocalScattering, profile.mVolumeShadows, profile.mAnisotropy,
            !outdoors && !submerged ? profile.mInteriorScattering : 0.f);
        const bool ground = air && outside && config.mScatter && profile.mGroundMist > 0;
        if (ground)
        {
            const auto& grid = exterior->mistGrid(look.eye);
            std::copy(grid.begin(), grid.end(), &data[36 + 3 * Render::LightingProfile::maxVolumes]);
        }
        data[32] = vsg::vec4(ground ? profile.mGroundMist : 0.f, air && config.mWater ? profile.mRiverMist : 0.f,
            air ? profile.mMoonShafts : 0.f, submerged && outside ? profile.mUnderwaterShafts : 0.f);
        const float reach = submerged ? 1600.f : outdoors ? 8192.f : 2048.f;
        const unsigned count = config.mScatter && profile.mLightVolumes > 0 ? profile.mVolumeCount : 0;
        data[33] = vsg::vec4(config.mScatter ? 1.f + 2.f * config.mVolumeQuality : 0.f, std::min(reach, farPlane),
            float(submerged), float(count));
        for (unsigned i = 0; i < count; ++i)
        {
            const auto& source = profile.mVolumes[i];
            const auto toEye = [&](glm::vec3 p) { return (viewMatrix * vsg::dvec4(p.x, p.y, p.z, 1.)).xyz; };
            const auto start = toEye(source.mStart);
            const auto delta = toEye(source.mEnd) - start;
            const double length = vsg::length(delta);
            data[36 + i * 3] = vsg::vec4(vsg::vec3(start), source.mRadius);
            data[37 + i * 3] = vsg::vec4(vsg::vec3(delta / std::max(.0001, length)), float(length));
            data[38 + i * 3]
                = vsg::vec4(source.mColor.x, source.mColor.y, source.mColor.z, source.mDensity * profile.mLightVolumes);
        }
        data[26]
            = vsg::vec4(profile.mCloudCoverage, profile.mCloudDensity, profile.mCloudAltitude, profile.mCloudLighting);
        if (outdoors)
        {
            const auto& weather = *exterior->water();
            const double seconds = weather[3].y;
            const double delta = std::clamp(seconds - mCloudTime, 0., .25);
            mCloudTime = seconds;
            const auto axis = weather[4];
            const double blend = weather[2].y;
            const auto drift = vsg::dvec2(std::lerp(axis.x, axis.z, blend), std::lerp(axis.y, axis.w, blend))
                * (delta * (56. + std::abs(weather[2].z) * 9.));
            mWindOffset += drift;
            // Integrate velocity on the simulation clock. Changes in weather
            // or slider speed must not jump back to a different noise phase.
            mMistOffset += vsg::dvec3(drift.x * .36, drift.y * .36, delta * 36.) * double(profile.mMistSpeed);
        }
        data[34] = vsg::vec4(profile.mMistHeight, profile.mMistTurbulence, profile.mMistDispersion, profile.mMistCoverage);
        data[35] = vsg::vec4(vsg::vec3(mMistOffset), 0.f);
        data[27] = vsg::vec4(float(mWindOffset.x), float(mWindOffset.y), float(profile.mCloudQuality), 0.f);
        data[28]
            = vsg::vec4(profile.mReflections, profile.mReflectionProbe, profile.mIndirectLight, profile.mIrradiance);
        data[29] = vsg::vec4(float(config.mTraceQuality),
            float(!changed && underwater == mPreviousUnderwater && vsg::length(look.eye - mPreviousEye) < 256.),
            float(vsg::length(look.eye - mPreviousEye)), 0.f);
        mPreviousUnderwater = underwater;
        mPreviousClip = clip;
        mPreviousEye = look.eye;
        for (size_t i = 0; i < effects.size(); ++i)
        {
            auto& params = *mParameters[i];
            for (size_t k = 0; k < effects[i].mValues.size(); ++k)
                params[k / 4][k % 4] = effects[i].mValues[k];
            params[4].x = static_cast<float>(time);
            params.dirty();
        }
        postSettings(data);
        data[12] = vsg::vec4(
            config.mBloom ? profile.mBloom : 0.f, profile.mBloomThreshold, profile.mBloomRadius, profile.mShadowLift);
        data[13] = vsg::vec4(profile.mFilmic, profile.mContrast, profile.mSaturation, profile.mTemperature);
        mData->dirty();
        return changed;
    }

    void VsgEffects::attach(const SceneGraphs& graphs, vsg::RenderGraph& output, vsg::ref_ptr<vsg::Camera> camera,
        vsg::ref_ptr<vsg::Group> scene, vsg::ref_ptr<vsg::Group> models, const VsgActors* actors,
        vsg::ref_ptr<vsg::Group> effects, const VsgExterior* exterior, vsg::ref_ptr<vsg::vec4Array> lights)
    {
        const auto& config = mConfig;
        auto& window = *graphs.mMain.window;
        const VkFormat format = config.mHdr ? hdrFormat : window.surfaceFormat().format;
        Image sky, shadows, clouds;
        const auto viewport = [&](unsigned w, unsigned h) {
            return vsg::Camera::create(
                camera->projectionMatrix, camera->viewMatrix, vsg::ViewportState::create(0, 0, w, h));
        };
        auto environment = exterior ? exterior->water() : vsg::vec4Array::create(39u, vsg::vec4{});
        // A single repeating 3D lattice feeds both clouds and water mist.
        // Keep a tiny valid 3D binding when both effects are disabled.
        Image noise;
        {
            const unsigned side = config.mCloudSize || (config.mScatter && config.mWater) ? 64u : 2u;
            auto lattice = vsg::ubyteArray3D::create(side, side, side);
            lattice->properties.format = VK_FORMAT_R8_UNORM;
            uint32_t seed = 3721;
            for (auto& sample : *lattice)
            {
                seed = seed * 1664525u + 1013904223u;
                sample = static_cast<uint8_t>(seed >> 24);
            }
            auto sampler = vsg::Sampler::create();
            sampler->maxLod = 0;
            noise = vsg::ImageInfo::create(sampler, lattice);
        }
        if (const auto size = config.mCloudSize)
        {
            // Render the full sky once before either view. This attachment has no
            // camera jitter and its angular coordinates survive a change of view.
            Target dome(window, size, size, format, true, {}, 0, DepthPass::None);
            auto history = History::create(window.getDevice().get(), dome);
            graphs.mReflection.addChild(history);
            auto draw = composite(
                { vsg::DescriptorBuffer::create(mData, 0), vsg::DescriptorBuffer::create(lights, 1),
                    vsg::DescriptorBuffer::create(environment, 2), vsg::DescriptorImage::create(noise, 3),
                    vsg::DescriptorImage::create(history->mColor.mPrevious, 4) },
                CompositeStage::Clouds);
            dome.mGraph->addChild(sceneView(viewport(size, size), draw));
            graphs.mReflection.addChild(dome.mGraph);
            clouds = dome.mColor;
            (*mData)[25].w = 0;
            mData->dirty();
        }
        if (config.mSkyWidth)
        {
            Target background(window, config.mSkyWidth, config.mSkyHeight, format);
            auto skyCamera = vsg::Camera::create(camera->projectionMatrix, camera->viewMatrix,
                vsg::ViewportState::create(0, 0, config.mSkyWidth, config.mSkyHeight));
            background.mGraph->addChild(sceneView(skyCamera, litView(exterior->sky(), mViewData, {}, {}, {}, clouds)));
            graphs.mMain.addChild(background.mGraph);
            sky = background.mColor;
        }
        if (!config.offscreen())
        {
            auto view = sceneView(camera, litView(scene, mViewData, {}, sky, {}, {}, mBounceField));
            view->bins.push_back(makeBlendBin());
            output.addChild(view);
            return;
        }
        Target world(window, config.mWidth, config.mHeight, format, config.mTemporal && !config.mAccumulate);
        std::optional<Target> resolved;
        if (config.mAccumulate)
            resolved.emplace(window, config.mWidth, config.mHeight, format, true);
        Image lastColor = world.mColor, lastDepth = world.mDepth;
        if (config.mTemporal)
        {
            auto history = History::create(window.getDevice().get(), resolved ? *resolved : world);
            lastColor = history->mColor.mPrevious;
            lastDepth = history->mDepth.mPrevious;
            graphs.mMain.addChild(history);
            (*mData)[18].x = 0;
            mData->dirty();
        }
        Image mirrorColor = world.mColor;
        if (config.mShadow)
        {
            shadows = shadowArray(window.getDevice().get(), config.mShadow,
                config.mCascades + unsigned(config.mRain) + config.mSpotShadows);
            invalidateShadows();
            auto group = vsg::Group::create();
            auto fixed = mCache ? vsg::Group::create() : group;
            Image cached;
            if (mCache)
                cached = shadowArray(window.getDevice().get(), config.mShadow, config.mCascades);
            if (config.mTerrain)
                fixed->addChild(exterior->terrain());
            if (config.mObjects)
            {
                group->addChild(models);
                group->addChild(exterior->casters());
                fixed->addChild(exterior->staticCasters());
            }
            if (config.mObjects && actors)
                group->addChild(actors->objects());
            if (config.mActors && actors)
                group->addChild(actors->characters());
            if (config.mPlayer && actors)
                group->addChild(actors->player());
            auto blend = vsg::ColorBlendState::create();
            blend->attachments.clear();
            auto raster = vsg::RasterizationState::create();
            raster->cullMode = config.mCullFront ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE;
            // Reverse depth moves casters away from the light with negative bias.
            raster->depthBiasEnable = VK_TRUE;
            raster->depthBiasConstantFactor = -config.mBias;
            raster->depthBiasSlopeFactor = -config.mSlope;
            auto depth = vsg::DepthStencilState::create();
            if (mRainCamera)
            {
                auto roofs = vsg::Group::create();
                roofs->addChild(models);
                roofs->addChild(exterior->terrain());
                roofs->addChild(exterior->casters());
                roofs->addChild(exterior->staticCasters());
                if (actors)
                    roofs->addChild(actors->objects());
                Target rain(
                    window, config.mShadow, config.mShadow, format, false, shadows, config.mCascades, DepthPass::Clear);
                auto view = sceneView(mRainCamera, roofs, ScenePass::Shadow);
                view->mask <<= config.mCascades;
                auto coverage = vsg::RasterizationState::create();
                coverage->cullMode = VK_CULL_MODE_NONE;
                view->overridePipelineStates = { blend, coverage, depth };
                rain.mGraph->addChild(view);
                graphs.mShadows[config.mCascades % graphs.mShadows.size()]->addChild(rain.mGraph);
            }
            for (unsigned i = 0; i < config.mSpotShadows; ++i)
            {
                const unsigned layer = config.mCascades + unsigned(config.mRain) + i;
                auto casters = vsg::Group::create();
                casters->addChild(group);
                if (mCache)
                    casters->addChild(fixed);
                // Unlike the sun, an indoor emitter is inside the shell.
                if (!config.mObjects)
                {
                    casters->addChild(models);
                    if (actors)
                        casters->addChild(actors->objects());
                }
                Target target(window, config.mShadow, config.mShadow, format, false, shadows, layer, DepthPass::Clear);
                auto view = sceneView(mSpotCameras[i], casters, ScenePass::Shadow);
                view->mask <<= layer;
                view->overridePipelineStates = { blend, raster, depth };
                auto region = RegionPass::create();
                region->mRegion = mSpotCameras[i]->viewportState;
                region->addChild(view);
                target.mGraph->addChild(region);
                auto pass = RegionPass::create();
                pass->mRegion = region->mRegion;
                pass->mNeedsClear = true;
                pass->addChild(target.mGraph);
                graphs.mShadows[layer % graphs.mShadows.size()]->addChild(pass);
            }
            for (unsigned layer = 0; layer < config.mCascades; ++layer)
            {
                auto& graph = *graphs.mShadows[layer % graphs.mShadows.size()];
                auto render = [&](vsg::ref_ptr<vsg::Group> geometry, Image target, DepthPass mode) {
                    Target caster(window, config.mShadow, config.mShadow, format, false, target, layer, mode);
                    auto view = sceneView(mCascades[layer], geometry, ScenePass::Shadow);
                    view->mask <<= layer;
                    view->overridePipelineStates = { blend, raster, depth };
                    caster.mGraph->addChild(view);
                    return caster.mGraph;
                };
                if (mCache)
                {
                    auto seed = ShadowSeed::create();
                    seed->mDirty = std::shared_ptr<bool>(mCache, &mCache->mLayers[layer].mDirty);
                    seed->mLayer = layer;
                    seed->mSource = cached;
                    seed->mTarget = shadows;
                    seed->addChild(render(fixed, cached, DepthPass::Cache));
                    graph.addChild(seed);
                }
                graph.addChild(render(group, shadows, mCache ? DepthPass::Overlay : DepthPass::Clear));
            }
        }
        if (mReflection)
        {
            Target reflection(window, config.mReflectionExtent, config.mReflectionExtent, format);
            auto group = vsg::Group::create();
            group->addChild(exterior->sky());
            group->addChild(exterior->terrain());
            if (config.mDetail >= 2)
            {
                group->addChild(models);
                group->addChild(exterior->objects());
            }
            if (config.mDetail >= 3)
            {
                group->addChild(effects);
                if (actors)
                    group->addChild(actors->objects());
            }
            if (config.mDetail >= 4 && actors)
            {
                group->addChild(actors->characters());
                group->addChild(actors->player());
            }
            auto mirror
                = sceneView(mReflection, litView(group, mMirrorData, shadows, {}, {}, clouds, mBounceField), ScenePass::Reflection);
            mirror->bins.push_back(makeBlendBin());
            auto region = RegionPass::create();
            region->mRegion = mReflection->viewportState;
            region->addChild(mirror);
            reflection.mGraph->addChild(region);
            auto pass = RegionPass::create();
            pass->mRegion = mReflection->viewportState;
            pass->mNeedsClear = true;
            pass->addChild(reflection.mGraph);
            graphs.mReflection.addChild(pass);
            mirrorColor = reflection.mColor;
        }
        auto foregroundBinding = config.mWater ? environmentBinding(mForegroundData, shadows, sky, clouds, mBounceField) : nullptr;
        auto mainView = sceneView(camera, litView(scene, mViewData, shadows, sky, foregroundBinding, clouds, mBounceField));
        auto sorted = makeBlendBin();
        mainView->bins.push_back(sorted);
        world.mGraph->addChild(mainView);
        graphs.mMain.addChild(world.mGraph);
        Image medium, meter, probe, indirect, scatter;
        if (config.mMeter)
        {
            (*mData)[25].w = 0;
            mData->dirty();
        }
        auto surface = config.mWater ? exterior->surfaceMap() : world.mColor;
        const auto makePass = [&](const Target& source, CompositeStage stage, Image bloom = {}) {
            return composite(
                { vsg::DescriptorBuffer::create(mData, 0), vsg::DescriptorBuffer::create(lights, 1),
                    vsg::DescriptorBuffer::create(environment, 2), vsg::DescriptorImage::create(source.mColor, 3),
                    vsg::DescriptorImage::create(source.mDepth, 4), vsg::DescriptorImage::create(mirrorColor, 5),
                    vsg::DescriptorImage::create(surface, 8), vsg::DescriptorImage::create(lastColor, 9),
                    vsg::DescriptorImage::create(lastDepth, 10),
                    vsg::DescriptorImage::create(bloom ? bloom : source.mColor, 11),
                    vsg::DescriptorImage::create(medium ? medium : source.mColor, 12),
                    vsg::DescriptorImage::create(meter ? meter : source.mColor, 13),
                    vsg::DescriptorImage::create(probe ? probe : source.mColor, 14),
                    vsg::DescriptorImage::create(indirect ? indirect : source.mColor, 15),
                    vsg::DescriptorImage::create(scatter ? scatter : source.mColor, 16),
                    vsg::DescriptorImage::create(noise, 17) },
                stage);
        };
        auto screen = vsg::Camera::create(camera->projectionMatrix, camera->viewMatrix,
            vsg::ViewportState::create(0, 0, config.mOutputWidth, config.mOutputHeight));
        const auto atmosphericPass = [&](Target& target, unsigned w, unsigned h, CompositeStage stage) {
            auto pass = litView(makePass(world, stage), mViewData, shadows, sky, {}, clouds, mBounceField);
            target.mGraph->addChild(sceneView(viewport(w, h), pass));
            graphs.mMain.addChild(target.mGraph);
        };
        if (config.mProbe)
        {
            // A world-aligned octahedral probe tracks the local environment across camera turns.
            constexpr unsigned size = 64;
            Target capture(window, size, size, format, true, {}, 0, DepthPass::None);
            auto history = History::create(window.getDevice().get(), capture);
            graphs.mMain.addChild(history);
            (*mData)[29].y = 0;
            mData->dirty();
            probe = history->mColor.mPrevious;
            atmosphericPass(capture, size, size, CompositeStage::Probe);
            probe = capture.mColor;
        }
        if (const auto quality = config.mTraceQuality)
        {
            if (config.mDiffuseBounce)
            {
                // All receivers gather from the same small set of area emitters. The
                // trace pass reads them at binding 15. Later passes read the trace result there.
                const unsigned rows = std::min(config.mHeight, 14 + 6 * quality);
                const unsigned columns = std::max(1u, (config.mWidth * rows + config.mHeight / 2) / config.mHeight);
                Target emitters(window, columns, rows, format, false, {}, 0, DepthPass::None);
                atmosphericPass(emitters, columns, rows, CompositeStage::Emitters);
                indirect = emitters.mColor;
            }
            const unsigned divisor = 5 - quality;
            const unsigned width = (config.mWidth + divisor - 1) / divisor;
            const unsigned height = (config.mHeight + divisor - 1) / divisor;
            Target rays(window, width, height, format, false, {}, 0, DepthPass::None);
            atmosphericPass(rays, width, height, CompositeStage::Trace);
            indirect = rays.mColor;
        }
        if (const auto quality = config.mVolumeQuality)
        {
            // Store the view-aligned volume as a tiled 2D array of depth slices.
            // Integrate at reduced resolution and reconstruct against scene depth.
            const unsigned spacing = quality == 4 ? 5 : 12 - 2 * quality;
            const unsigned w = 4 * ((config.mWidth + spacing - 1) / spacing);
            const unsigned h = (1 + 2 * quality) * ((config.mHeight + spacing - 1) / spacing);
            const unsigned divisor = quality >= 3 ? 2 : 4;
            const unsigned width = std::max(1u, config.mWidth / divisor);
            const unsigned height = std::max(1u, config.mHeight / divisor);
            const auto integrate = [&](Image& image, CompositeStage fill, CompositeStage resolve) {
                Target grid(window, w, h, format, false, {}, 0, DepthPass::None);
                atmosphericPass(grid, w, h, fill);
                image = grid.mColor;
                Target fog(window, width, height, format, false, {}, 0, DepthPass::None);
                atmosphericPass(fog, width, height, resolve);
                image = fog.mColor;
            };
            if (config.mSunVolume)
                integrate(medium, CompositeStage::Froxels, CompositeStage::Integrate);
            if (config.mScatter)
                integrate(scatter, CompositeStage::ScatterGrid, CompositeStage::ScatterIntegrate);
        }
        const bool hdrEffects = !config.mPrograms.empty() && config.mPrograms.front()->mHdr;
        const bool displayEffects = !config.mPrograms.empty() && !config.mPrograms.back()->mHdr;
        // Split the combined shader at the tone mapper only when a linear input is needed.
        const bool split
            = config.mWater || config.mTraceQuality || hdrEffects || config.mDetailFilter || config.mAccumulate;
        if (split)
        {
            // VSG collects the visible transparent draws and their transforms once. Replay
            // the same bin in the same command graph, after the water surface writes depth.
            // The second target has the same render pass and viewport as the first, so the
            // bin can reuse its compiled view pipelines even with render scaling enabled.
            Target water(window, config.mWidth, config.mHeight, format);
            water.mGraph->addChild(sceneView(
                camera, litView(makePass(world, CompositeStage::Water), mViewData, shadows, sky, {}, clouds)));

            if (config.mWater)
            {
                auto foreground = vsg::StateGroup::create();
                foreground->add(foregroundBinding);
                foreground->addChild(sorted);
                auto replay = sceneView(camera, foreground);
                replay->share(*mainView);
                replay->mask = foregroundMask;
                water.mGraph->addChild(replay);
            }
            graphs.mMain.addChild(water.mGraph);
            world = std::move(water);
        }

        // Resolve the complete jittered image, including the water mask,
        // foreground transparency and contact shading. Only then run NFX.
        if (resolved)
        {
            auto pass = litView(makePass(world, CompositeStage::Temporal), mViewData, shadows, sky);
            resolved->mGraph->addChild(sceneView(camera, pass));
            graphs.mMain.addChild(resolved->mGraph);
            world = std::move(*resolved);
        }
        if (config.mMeter)
        {
            Target exposure(window, 1, 1, format, true, {}, 0, DepthPass::None);
            auto history = History::create(window.getDevice().get(), exposure);
            graphs.mMain.addChild(history);
            meter = history->mColor.mPrevious;
            atmosphericPass(exposure, 1, 1, CompositeStage::Meter);
            meter = exposure.mColor;
        }
        // Carry the same full-resolution scene depth through the chain. A scaled
        // pass changes only the colour input of its successor.
        const auto execute = [&](bool hdr) {
            for (unsigned i = 0; i < config.mPrograms.size(); ++i)
            {
                const auto& program = *config.mPrograms[i];
                if (program.mHdr != hdr)
                    continue;
                auto draw = composite({ vsg::DescriptorImage::create(world.mColor, 0),
                    vsg::DescriptorImage::create(world.mDepth, 1), vsg::DescriptorBuffer::create(mParameters[i], 2) },
                    CompositeStage::Post, &program);
                if (!hdr && i + 1 == config.mPrograms.size() && program.mDivisor == 1)
                {
                    graphs.mFrames.stampEffect(output, i, false);
                    output.addChild(sceneView(screen, draw));
                    graphs.mFrames.stampEffect(output, i, true);
                    return true;
                }
                const auto w = std::max(1u, (hdr ? config.mWidth : config.mOutputWidth) / program.mDivisor);
                const auto h = std::max(1u, (hdr ? config.mHeight : config.mOutputHeight) / program.mDivisor);
                Target next(window, w, h, hdr ? format : window.surfaceFormat().format);
                auto viewport = vsg::Camera::create(camera->projectionMatrix, camera->viewMatrix,
                    vsg::ViewportState::create(0, 0, w, h));
                next.mGraph->addChild(sceneView(viewport, draw));
                graphs.mFrames.stampEffect(graphs.mMain, i, false);
                graphs.mMain.addChild(next.mGraph);
                graphs.mFrames.stampEffect(graphs.mMain, i, true);
                world.mColor = next.mColor;
            }
            return false;
        };
        execute(true);
        // Filter the linear scene before the display transform. Keep the original full-size
        // depth and colour intact. A bloom-only interior needs no extra full-size target.
        Image bloom;
        if (config.mBloom)
        {
            const auto filter = [&](Image input, unsigned divisor, CompositeStage stage, Image detail = {}) {
                const auto w = std::max(1u, config.mWidth / divisor);
                const auto h = std::max(1u, config.mHeight / divisor);
                auto viewport = vsg::Camera::create(
                    camera->projectionMatrix, camera->viewMatrix, vsg::ViewportState::create(0, 0, w, h));
                Target next(window, w, h, format, false, {}, 0, DepthPass::None);
                auto source = world;
                source.mColor = input;
                auto draw = litView(makePass(source, stage, detail), mViewData, shadows, sky);
                next.mGraph->addChild(sceneView(viewport, draw));
                graphs.mMain.addChild(next.mGraph);
                return next.mColor;
            };
            const auto half = filter(world.mColor, 2, CompositeStage::BloomExtract);
            const auto quarter = filter(half, 4, CompositeStage::BloomDown);
            const auto eighth = filter(quarter, 8, CompositeStage::BloomDown);
            bloom = filter(eighth, 16, CompositeStage::BloomDown);
            bloom = filter(bloom, 8, CompositeStage::BloomUp, eighth);
            bloom = filter(bloom, 4, CompositeStage::BloomUp, quarter);
            bloom = filter(bloom, 2, CompositeStage::BloomUp, half);
        }
        const auto stage = split ? CompositeStage::Post : CompositeStage::Combined;
        auto post = sceneView(screen, litView(makePass(world, stage, bloom), mViewData, shadows, sky));
        if (!displayEffects)
            output.addChild(post);
        else
        {
            Target display(window, config.mOutputWidth, config.mOutputHeight, window.surfaceFormat().format);
            display.mGraph->addChild(post);
            graphs.mMain.addChild(display.mGraph);
            world.mColor = display.mColor;
            if (!execute(false))
                output.addChild(sceneView(screen, litView(makePass(world, CompositeStage::Copy), mViewData, shadows, sky)));
        }
        if (!config.mPrograms.empty())
            Log(Debug::Verbose) << "VSG NFX passes: " << config.mPrograms.size();
        Log(Debug::Verbose) << "VSG effects: water=" << config.mWater << " reflection=" << config.mReflection
                            << " shadow=" << config.mShadow << " post=" << config.mPost
                            << " cascades=" << config.mCascades << " sky=" << config.mSkyWidth << "x"
                            << config.mSkyHeight << " world=" << config.mWidth << "x" << config.mHeight
                            << " temporal=" << config.mTemporal << " hdr=" << config.mHdr << " bloom=" << config.mBloom
                            << " accumulate=" << config.mAccumulate << " detailFilter=" << config.mDetailFilter
                            << " scatter=" << config.mScatter << " sunVolume=" << config.mSunVolume
                            << " cloudSize=" << config.mCloudSize << " volumeQuality=" << config.mVolumeQuality
                            << " meter=" << config.mMeter << " traceQuality=" << config.mTraceQuality
                            << " probe=" << config.mProbe << " rain=" << config.mRain
                            << " spotShadows=" << config.mSpotShadows;
    }
}
