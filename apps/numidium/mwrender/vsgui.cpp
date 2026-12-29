#include "vsgui.hpp"
#include "vsgpreviews.hpp"

#include "vsgscene.hpp"
#include "vsgtextures.hpp"
#include "vsgviews.hpp"

#include <components/debug/debuglog.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/myguiplatform/uibatch.hpp>

#include <MyGUI_VertexData.h>
#include <vsg/all.h>

#include <array>
#include <cstring>
#include <functional>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "collision.frag.hpp"
#include "collision.vert.hpp"
#include "ui.frag.hpp"
#include "ui.vert.hpp"

namespace MWRender
{
    namespace
    {
        using Vertex = MyGUI::Vertex;

        using MyGUIPlatform::Blend;

        struct Texture
        {
            vsg::ref_ptr<vsg::Image> mImage;
            vsg::ref_ptr<vsg::DescriptorSet> mDescriptor;
            MyGUIPlatform::Sampling mSampling;
            Render::UiTexturePtr mSource;
            std::weak_ptr<const std::vector<uint8_t>> mStreamPixels;
            unsigned mRevision = 0;
            size_t mLastFrame = 0;
        };

        struct Upload
        {
            VkImage mImage;
            VkBufferImageCopy mRegion;
        };

        struct Draw
        {
            Blend mBlend;
            VkDescriptorSet mDescriptor;
            uint32_t mFirst;
            uint32_t mCount;
        };

        class Renderer final : public UiPass
        {
            const VsgPreviews& mPreviews;
            vsg::ref_ptr<vsg::Context> mContext;
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ref_ptr<vsg::DescriptorSetLayout> mSetLayout;
            std::map<Blend, vsg::ref_ptr<vsg::GraphicsPipeline>> mPipelines;
            std::map<std::pair<bool, bool>, vsg::ref_ptr<vsg::Sampler>> mSamplers;
            std::array<std::unordered_map<const Render::UiTexture*, Texture>, 4> mTextures;
            std::array<std::unordered_map<std::shared_ptr<const MyGUIPlatform::RgbaStream>, Texture>, 4> mStreams;
            vsg::ref_ptr<vsg::GraphicsPipeline> mLinesPipeline, mTrianglesPipeline;
            uint32_t mLineCount = 0, mTriangleCount = 0;
            VkDeviceSize mLineOffset = 0;
            vsg::mat4 mViewProjection;
            bool mLoggedLines = false;
            Texture mWhite;
            VkExtent2D mExtent{};
            uint32_t mSrgb = 0;
            size_t mFrame = 0;
            std::vector<Draw> mDraws;
            std::vector<Upload> mUploads;
            std::vector<uint8_t> mBytes;
            struct Staging
            {
                vsg::ref_ptr<vsg::Buffer> mBuffer;
                std::vector<vsg::ref_ptr<vsg::DescriptorSet>> mDescriptors;
            };
            std::array<Staging, 2> mSlots;
            vsg::ref_ptr<vsg::Buffer> mBuffer;
            bool mLoggedUi = false;
            bool mLoggedVideo = false;

            void buildPipelines()
            {
                const vsg::DescriptorSetLayoutBindings bindings{ { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                    VK_SHADER_STAGE_FRAGMENT_BIT, nullptr } };
                mSetLayout = vsg::DescriptorSetLayout::create(bindings);
                mLayout = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ mSetLayout },
                    vsg::PushConstantRanges{
                        { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4 }, { VK_SHADER_STAGE_VERTEX_BIT, 16, 64 } });
                const vsg::ShaderStages stages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                                    vsg::ShaderModule::SPIRV(std::begin(ui_vert), std::end(ui_vert))),
                    vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                        vsg::ShaderModule::SPIRV(std::begin(ui_frag), std::end(ui_frag))) };
                auto input = vsg::VertexInputState::create();
                input->vertexBindingDescriptions = { { 0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX } };
                input->vertexAttributeDescriptions = { { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, x) },
                    { 1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, colour) },
                    { 2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, u) } };
                auto raster = vsg::RasterizationState::create();
                raster->cullMode = VK_CULL_MODE_NONE;
                auto depth = vsg::DepthStencilState::create();
                depth->depthTestEnable = depth->depthWriteEnable = false;
                for (Blend mode : { Blend::Alpha, Blend::Additive, Blend::Premultiplied })
                {
                    auto blend = vsg::ColorBlendState::create();
                    blend->configureAttachments(true);
                    auto& attachment = blend->attachments.front();
                    // Only RGB is composited. The desktop surface stays opaque.
                    attachment.colorWriteMask
                        = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
                    if (mode == Blend::Additive)
                        attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
                    if (mode == Blend::Premultiplied)
                        attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;

                    vsg::GraphicsPipelineStates states{ input, vsg::InputAssemblyState::create(), raster, depth,
                        vsg::MultisampleState::create(), blend, vsg::ViewportState::create(0, 0, 1, 1),
                        vsg::DynamicState::create(VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR) };
                    auto pipeline = vsg::GraphicsPipeline::create(mLayout, stages, states);
                    pipeline->compile(*mContext);
                    mPipelines.emplace(mode, pipeline);
                }

                const auto makePipeline
                    = [&](vsg::ShaderStages shaders, vsg::ref_ptr<vsg::VertexInputState> vertices,
                          VkPrimitiveTopology topology, vsg::ref_ptr<vsg::DepthStencilState> depthState) {
                          auto assembly = vsg::InputAssemblyState::create();
                          assembly->topology = topology;
                          auto blend = vsg::ColorBlendState::create();
                          blend->configureAttachments(true);
                          depthState->depthWriteEnable = false;
                          vsg::GraphicsPipelineStates states{ vertices, assembly, raster, depthState,
                              vsg::MultisampleState::create(), blend, vsg::ViewportState::create(0, 0, 1, 1),
                              vsg::DynamicState::create(VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR) };
                          auto pipeline = vsg::GraphicsPipeline::create(mLayout, shaders, states);
                          pipeline->compile(*mContext);
                          return pipeline;
                      };
                auto lines = vsg::VertexInputState::create();
                lines->vertexBindingDescriptions = { { 0, sizeof(Render::DebugVertex), VK_VERTEX_INPUT_RATE_VERTEX } };
                lines->vertexAttributeDescriptions = { { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
                    { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Render::DebugVertex, mColor) } };
                const vsg::ShaderStages debugStages{ vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                                                         vsg::ShaderModule::SPIRV(
                                                             std::begin(collision_vert), std::end(collision_vert))),
                    vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                        vsg::ShaderModule::SPIRV(std::begin(collision_frag), std::end(collision_frag))) };
                mTrianglesPipeline = makePipeline(
                    debugStages, lines, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, vsg::DepthStencilState::create());
                mLinesPipeline = makePipeline(
                    debugStages, lines, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, vsg::DepthStencilState::create());
            }

            void allocate(Texture& target, uint32_t w, uint32_t h, VkFormat format)
            {
                if (target.mImage && target.mImage->extent.width == w && target.mImage->extent.height == h
                    && target.mImage->format == format)
                    return;
                auto image = vsg::Image::create();
                image->extent = { w, h, 1 };
                image->format = format;
                image->mipLevels = image->arrayLayers = 1;
                image->usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
                auto view = vsg::createImageView(mContext->device.get(), image, VK_IMAGE_ASPECT_COLOR_BIT);
                const bool wrapS = target.mSampling.mRepeatS;
                const bool wrapT = target.mSampling.mRepeatT;
                auto& sampler = mSamplers[{ wrapS, wrapT }];
                if (!sampler)
                {
                    sampler = vsg::Sampler::create();
                    sampler->addressModeU
                        = wrapS ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    sampler->addressModeV
                        = wrapT ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    sampler->maxLod = 0.f;
                }
                auto info = vsg::ImageInfo::create(sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                auto descriptor
                    = vsg::DescriptorSet::create(mSetLayout, vsg::Descriptors{ vsg::DescriptorImage::create(info, 0) });
                descriptor->compile(*mContext);
                target.mDescriptor = descriptor;
                target.mImage = image;
            }

            uint8_t* stage(Texture& target, uint32_t w, uint32_t h, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM)
            {
                allocate(target, w, h, format);
                const bool smallBlock
                    = format == VK_FORMAT_BC1_RGB_UNORM_BLOCK || format == VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
                const size_t size = format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R32_SFLOAT
                    ? size_t(w) * h * 4
                    : size_t((w + 3) / 4) * ((h + 3) / 4) * (smallBlock ? 8 : 16);
                VkBufferImageCopy region{};
                region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                region.imageExtent = { w, h, 1 };
                region.bufferOffset = (mBytes.size() + 15) & ~size_t(15);
                mBytes.resize(region.bufferOffset + size);
                mUploads.push_back({ target.mImage->vk(mContext->deviceID), region });
                return mBytes.data() + region.bufferOffset;
            }

            Texture& streamTexture(const MyGUIPlatform::Batch& batch)
            {
                const auto& stream = batch.mStream;
                auto& target = mStreams[batch.mSampling.index()][stream];
                target.mSampling = batch.mSampling;
                target.mLastFrame = mFrame;
                const auto& pixels = stream->mPixels;
                if (!pixels || (target.mRevision == stream->mRevision && target.mStreamPixels.lock() == pixels))
                    return target;
                const auto w = static_cast<uint32_t>(stream->mWidth);
                const auto h = static_cast<uint32_t>(stream->mHeight);
                if (!w || !h || pixels->size() != size_t(w) * h * 4)
                    throw std::runtime_error("Invalid UI stream frame");
                std::memcpy(stage(target, w, h), pixels->data(), pixels->size());
                target.mStreamPixels = pixels;
                target.mRevision = stream->mRevision;
                if (!std::exchange(mLoggedVideo, true))
                    Log(Debug::Verbose) << "VSG UI dynamic image: " << w << "x" << h;
                return target;
            }

            Texture& texture(const MyGUIPlatform::Batch& batch)
            {
                auto* source = batch.mTexture.get();
                if (!source)
                    return mWhite;
                auto& target = mTextures[batch.mSampling.index()][source];
                target.mSampling = batch.mSampling;
                if (target.mLastFrame == mFrame)
                    return target;
                target.mLastFrame = mFrame;
                target.mSource = batch.mTexture;
                const auto& image = source->mImage;
                if (!image)
                {
                    if (auto view = mPreviews.find(source))
                    {
                        if (!target.mDescriptor || target.mImage != view->image)
                        {
                            target.mImage = view->image;
                            auto sampler = vsg::Sampler::create();
                            sampler->addressModeU = sampler->addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                            auto info = vsg::ImageInfo::create(sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                            target.mDescriptor = vsg::DescriptorSet::create(
                                mSetLayout, vsg::Descriptors{ vsg::DescriptorImage::create(info, 0) });
                            target.mDescriptor->compile(*mContext);
                        }
                    }
                    else if (source->mWidth && source->mHeight && !target.mDescriptor && !target.mRevision++)
                        Log(Debug::Warning)
                            << "Unregistered VSG UI target " << source->mWidth << "x" << source->mHeight;
                    return target;
                }
                if (target.mDescriptor)
                    return target;
                const auto w = image->mWidth;
                const auto h = image->mHeight;
                if (!w || !h)
                    return mWhite;
                if (image->mFormat == Render::TextureFormat::RGBA8 && image->mPixels.size() >= size_t(w) * h * 4)
                    std::memcpy(stage(target, w, h), image->mPixels.data(), size_t(w) * h * 4);
                else
                {
                    auto pixels = copyVsgPixels(*image);
                    auto* data = stage(target, w, h, pixels->properties.format);
                    const auto size = mBytes.size() - mUploads.back().mRegion.bufferOffset;
                    if (size > pixels->dataSize())
                        throw std::runtime_error("Truncated UI texture");
                    std::memcpy(data, pixels->dataPointer(), size);
                }
                return target;
            }

        public:
            Renderer(vsg::Window& window, const VsgPreviews& previews)
                : mPreviews(previews)
                , mContext(vsg::Context::create(window.getDevice().get()))
            {
                mContext->renderPass = window.getOrCreateRenderPass();
                const auto format = window.surfaceFormat().format;
                mSrgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB;
                buildPipelines();
            }

            void prepare(std::span<const MyGUIPlatform::Batch> batches, VkExtent2D extent, const VsgScene* scene,
                unsigned slot) override
            {
                auto& staging = mSlots.at(slot);
                staging.mDescriptors.clear();
                mBuffer = staging.mBuffer;
                ++mFrame;
                mExtent = extent;
                mUploads.clear();
                mDraws.clear();
                size_t bytes = 0;
                for (const auto& batch : batches)
                    bytes += batch.mVertexCount * sizeof(Vertex);
                mBytes.resize(bytes);
                if (!mWhite.mImage)
                    std::memset(stage(mWhite, 1, 1), 255, 4);
                mLineCount = mTriangleCount = 0;
                if (scene && (!scene->debugGeometry().mLines.empty() || !scene->debugGeometry().mTriangles.empty()))
                {
                    const auto& geometry = scene->debugGeometry();
                    mLineCount = static_cast<uint32_t>(geometry.mLines.size());
                    mTriangleCount = static_cast<uint32_t>(geometry.mTriangles.size());
                    mLineOffset = mBytes.size();
                    const auto append = [&](std::span<const Render::DebugVertex> vertices) {
                        if (vertices.empty())
                            return;
                        const auto start = mBytes.size();
                        mBytes.resize(start + vertices.size_bytes());
                        std::memcpy(mBytes.data() + start, vertices.data(), vertices.size_bytes());
                    };
                    append(geometry.mTriangles);
                    append(geometry.mLines);
                    const auto camera = scene->camera();
                    mViewProjection
                        = vsg::mat4(camera->projectionMatrix->transform() * camera->viewMatrix->transform());
                    if (mLineCount && !std::exchange(mLoggedLines, true))
                        Log(Debug::Verbose) << "VSG collision edges: " << mLineCount / 2;
                }
                uint32_t first = 0;
                for (const auto& batch : batches)
                {
                    if (!batch.mVertexCount || !batch.mVertices)
                        continue;
                    auto& image = batch.mStream ? streamTexture(batch) : texture(batch);
                    if (!image.mDescriptor)
                        continue;
                    const size_t size = batch.mVertexCount * sizeof(Vertex);
                    if (batch.mVertexCount > batch.mVertices->size())
                        throw std::runtime_error("UI batch exceeds its vertex array");
                    std::memcpy(mBytes.data() + first * sizeof(Vertex), batch.mVertices->data(), size);
                    const auto count = static_cast<uint32_t>(batch.mVertexCount);
                    const auto blend = batch.mBlend;
                    const auto descriptor = image.mDescriptor->vk(mContext->deviceID);
                    if (!mDraws.empty() && mDraws.back().mDescriptor == descriptor && mDraws.back().mBlend == blend)
                        mDraws.back().mCount += count;
                    else
                    {
                        staging.mDescriptors.push_back(image.mDescriptor);
                        mDraws.push_back({ blend, descriptor, first, count });
                    }
                    first += count;
                }
                const auto expired = [&](const auto& pair) { return pair.second.mLastFrame + 3 < mFrame; };
                for (auto& textures : mTextures)
                    std::erase_if(textures, expired);
                for (auto& streams : mStreams)
                    std::erase_if(streams, expired);
                if (!mBuffer || mBuffer->size < mBytes.size())
                    mBuffer = vsg::createBufferAndMemory(mContext->device.get(), mBytes.size() + 65536,
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                staging.mBuffer = mBuffer;
                if (!mBytes.empty())
                    mBuffer->getDeviceMemory(mContext->deviceID)->copy(0, mBytes.size(), mBytes.data());
                if (first > 6 && !std::exchange(mLoggedUi, true))
                    Log(Debug::Info) << "VSG UI: " << mDraws.size() << " batches, " << first << " vertices";
            }

            void upload(vsg::CommandBuffer& cmd) const
            {
                // A previous frame may still be sampling the same video image.
                if (mUploads.empty())
                    return;
                std::vector<VkImageMemoryBarrier> barriers;
                barriers.reserve(mUploads.size());
                for (const auto& item : mUploads)
                {
                    VkImageMemoryBarrier barrier{};
                    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                    barrier.image = item.mImage;
                    barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    barriers.push_back(barrier);
                }
                const auto count = static_cast<uint32_t>(barriers.size());
                vkCmdPipelineBarrier(cmd.vk(), VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, count, barriers.data());
                for (const auto& item : mUploads)
                    vkCmdCopyBufferToImage(cmd.vk(), mBuffer->vk(cmd.deviceID), item.mImage,
                        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &item.mRegion);
                for (auto& barrier : barriers)
                {
                    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
                    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                }
                vkCmdPipelineBarrier(cmd.vk(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
                    0, nullptr, 0, nullptr, count, barriers.data());
            }

            void draw(vsg::CommandBuffer& cmd) const
            {
                if (!mTriangleCount && !mLineCount && mDraws.empty())
                    return;
                const auto layout = mLayout->vk(cmd.deviceID);
                const auto buffer = mBuffer->vk(cmd.deviceID);
                const VkDeviceSize offset = 0;
                const VkViewport viewport{ 0, 0, static_cast<float>(mExtent.width), static_cast<float>(mExtent.height),
                    0, 1 };
                const VkRect2D scissor{ { 0, 0 }, mExtent };
                vkCmdSetViewport(cmd.vk(), 0, 1, &viewport);
                vkCmdSetScissor(cmd.vk(), 0, 1, &scissor);
                vkCmdBindVertexBuffers(cmd.vk(), 0, 1, &buffer, &offset);
                vkCmdPushConstants(cmd.vk(), layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(mSrgb), &mSrgb);
                if (mLineCount || mTriangleCount)
                {
                    vkCmdPushConstants(
                        cmd.vk(), layout, VK_SHADER_STAGE_VERTEX_BIT, 16, sizeof(mViewProjection), &mViewProjection);
                    vkCmdBindVertexBuffers(cmd.vk(), 0, 1, &buffer, &mLineOffset);
                    if (mTriangleCount)
                    {
                        vkCmdBindPipeline(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, mTrianglesPipeline->vk(0));
                        vkCmdDraw(cmd.vk(), mTriangleCount, 1, 0, 0);
                    }
                    if (mLineCount)
                    {
                        vkCmdBindPipeline(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, mLinesPipeline->vk(0));
                        vkCmdDraw(cmd.vk(), mLineCount, 1, mTriangleCount, 0);
                    }
                    vkCmdBindVertexBuffers(cmd.vk(), 0, 1, &buffer, &offset);
                }
                VkPipeline bound = VK_NULL_HANDLE;
                for (const auto& draw : mDraws)
                {
                    auto pipeline = mPipelines.at(draw.mBlend)->vk(0);
                    if (bound != pipeline)
                    {
                        vkCmdBindPipeline(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                        bound = pipeline;
                    }
                    vkCmdBindDescriptorSets(
                        cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &draw.mDescriptor, 0, nullptr);
                    vkCmdDraw(cmd.vk(), draw.mCount, 1, draw.mFirst, 0);
                }
            }
        };

        class UiCommand : public vsg::Inherit<vsg::Command, UiCommand>
        {
            std::function<void(vsg::CommandBuffer&)> mRecord;

        public:
            explicit UiCommand(std::function<void(vsg::CommandBuffer&)> record)
                : mRecord(std::move(record))
            {
            }
            void record(vsg::CommandBuffer& cmd) const override { mRecord(cmd); }
        };
    }

    std::shared_ptr<UiPass> addUiPass(vsg::Window& window, vsg::CommandGraph& uploads, const SceneGraphs& graphs,
        VsgScene* scene, const VsgPreviews& previews, std::shared_ptr<UiPass> previous)
    {
        if (scene)
            uploads.addChild(scene->compute());
        previews.attach(graphs.mMain);
        auto renderer
            = previous ? std::static_pointer_cast<Renderer>(previous) : std::make_shared<Renderer>(window, previews);
        uploads.addChild(UiCommand::create([renderer](vsg::CommandBuffer& cmd) { renderer->upload(cmd); }));
        auto render = vsg::RenderGraph::create(vsg::ref_ptr<vsg::Window>(&window));
        render->setClearValues({ { 0.f, 0.f, 0.f, 1.f } });
        if (scene)
        {
            scene->attach(graphs, *render);
        }
        render->addChild(UiCommand::create([renderer](vsg::CommandBuffer& cmd) { renderer->draw(cmd); }));
        graphs.mMain.addChild(render);
        return renderer;
    }
}
