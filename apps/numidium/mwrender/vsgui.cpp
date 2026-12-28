#include "vsgui.hpp"
#include "vsgpreviews.hpp"

#include "vsgscene.hpp"
#include "vsgtextures.hpp"
#include "vsgviews.hpp"
#include <components/sceneutil/depth.hpp>

#include <components/debug/debuglog.hpp>

#include <MyGUI_VertexData.h>
#include <osg/BlendFunc>
#include <osg/GLExtensions>
#include <osg/State>
#include <vsg/all.h>

#include <cstring>
#include <functional>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "collision.frag.hpp"
#include "collision.vert.hpp"
#include "layer.frag.hpp"
#include "ui.frag.hpp"
#include "ui.vert.hpp"

namespace MWRender
{
    namespace
    {
        using Vertex = MyGUI::Vertex;

        enum class Blend
        {
            Opaque,
            Alpha,
            Additive,
            Premultiplied,
        };

        Blend blendMode(const MyGUIPlatform::Batch& batch)
        {
            if (batch.mStateSet)
            {
                const auto* blend = dynamic_cast<const osg::BlendFunc*>(
                    batch.mStateSet->getAttribute(osg::StateAttribute::BLENDFUNC));
                if (blend && blend->getDestination() == GL_ONE)
                    return Blend::Additive;
                if (blend && blend->getSource() == GL_ONE)
                    return Blend::Premultiplied;
            }
            return Blend::Alpha;
        }

        struct Texture
        {
            vsg::ref_ptr<vsg::Image> mImage;
            vsg::ref_ptr<vsg::DescriptorSet> mDescriptor;
            osg::ref_ptr<osg::Texture2D> mSource;
            const osg::Image* mPixels = nullptr;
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

        // Only scene and preview targets still produced by OSG cross this boundary.
        // Font atlases, image assets and decoder frames go directly from CPU to Vulkan.
        class PixelPack
        {
            GLint mAlignment = 4;
#ifndef OSG_GLES2_AVAILABLE
            GLint mRowLength = 0;
            GLint mSkipRows = 0;
            GLint mSkipPixels = 0;
            GLint mPixelBuffer = 0;
            osg::GLExtensions* mExtensions = nullptr;
#endif

        public:
            explicit PixelPack(osg::State& state)
            {
                glGetIntegerv(GL_PACK_ALIGNMENT, &mAlignment);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
#ifndef OSG_GLES2_AVAILABLE
                glGetIntegerv(GL_PACK_ROW_LENGTH, &mRowLength);
                glGetIntegerv(GL_PACK_SKIP_ROWS, &mSkipRows);
                glGetIntegerv(GL_PACK_SKIP_PIXELS, &mSkipPixels);
                glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &mPixelBuffer);
                glPixelStorei(GL_PACK_ROW_LENGTH, 0);
                glPixelStorei(GL_PACK_SKIP_ROWS, 0);
                glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
                if (mPixelBuffer)
                {
                    mExtensions = state.get<osg::GLExtensions>();
                    mExtensions->glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                }
#endif
            }

            ~PixelPack()
            {
                glPixelStorei(GL_PACK_ALIGNMENT, mAlignment);
#ifndef OSG_GLES2_AVAILABLE
                glPixelStorei(GL_PACK_ROW_LENGTH, mRowLength);
                glPixelStorei(GL_PACK_SKIP_ROWS, mSkipRows);
                glPixelStorei(GL_PACK_SKIP_PIXELS, mSkipPixels);
                if (mPixelBuffer)
                    mExtensions->glBindBuffer(GL_PIXEL_PACK_BUFFER, mPixelBuffer);
#endif
            }
        };

        class Renderer final : public UiPass
        {
            const VsgPreviews& mPreviews;
            vsg::ref_ptr<vsg::Context> mContext;
            vsg::ref_ptr<vsg::PipelineLayout> mLayout;
            vsg::ref_ptr<vsg::DescriptorSetLayout> mSetLayout;
            std::map<Blend, vsg::ref_ptr<vsg::GraphicsPipeline>> mPipelines;
            std::map<std::tuple<bool, bool, bool>, vsg::ref_ptr<vsg::Sampler>> mSamplers;
            std::unordered_map<const osg::Texture2D*, Texture> mTextures;
            Texture mWorld;
            Texture mDepth;
            vsg::ref_ptr<vsg::GraphicsPipeline> mLayerPipeline;
            vsg::ref_ptr<vsg::GraphicsPipeline> mLinesPipeline;
            bool mLayer = false;
            uint32_t mLineCount = 0;
            VkDeviceSize mLineOffset = 0;
            vsg::mat4 mViewProjection;
            bool mLoggedLayer = false;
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
            bool mLoggedTarget = false;

            void buildPipelines()
            {
                const vsg::DescriptorSetLayoutBindings bindings{ { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                    VK_SHADER_STAGE_FRAGMENT_BIT, nullptr } };
                mSetLayout = vsg::DescriptorSetLayout::create(bindings);
                mLayout = vsg::PipelineLayout::create(vsg::DescriptorSetLayouts{ mSetLayout, mSetLayout },
                    vsg::PushConstantRanges{
                        { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 }, { VK_SHADER_STAGE_VERTEX_BIT, 16, 64 } });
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
                for (Blend mode : { Blend::Opaque, Blend::Alpha, Blend::Additive, Blend::Premultiplied })
                {
                    auto blend = vsg::ColorBlendState::create();
                    blend->configureAttachments(mode != Blend::Opaque);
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

                auto layerDepth = vsg::DepthStencilState::create();
                layerDepth->depthCompareOp = VK_COMPARE_OP_ALWAYS;
                const auto makePipeline
                    = [&](vsg::ShaderStages shaders, vsg::ref_ptr<vsg::VertexInputState> vertices,
                          VkPrimitiveTopology topology, vsg::ref_ptr<vsg::DepthStencilState> depthState) {
                          auto assembly = vsg::InputAssemblyState::create();
                          assembly->topology = topology;
                          vsg::GraphicsPipelineStates states{ vertices, assembly, raster, depthState,
                              vsg::MultisampleState::create(), vsg::ColorBlendState::create(),
                              vsg::ViewportState::create(0, 0, 1, 1),
                              vsg::DynamicState::create(VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR) };
                          auto pipeline = vsg::GraphicsPipeline::create(mLayout, shaders, states);
                          pipeline->compile(*mContext);
                          return pipeline;
                      };
                mLayerPipeline
                    = makePipeline({ stages[0],
                                       vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                                           vsg::ShaderModule::SPIRV(std::begin(layer_frag), std::end(layer_frag))) },
                        input, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, layerDepth);
                auto lines = vsg::VertexInputState::create();
                lines->vertexBindingDescriptions = { { 0, sizeof(vsg::vec3), VK_VERTEX_INPUT_RATE_VERTEX } };
                lines->vertexAttributeDescriptions = { { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 } };
                mLinesPipeline = makePipeline(
                    { vsg::ShaderStage::create(VK_SHADER_STAGE_VERTEX_BIT, "main",
                          vsg::ShaderModule::SPIRV(std::begin(collision_vert), std::end(collision_vert))),
                        vsg::ShaderStage::create(VK_SHADER_STAGE_FRAGMENT_BIT, "main",
                            vsg::ShaderModule::SPIRV(std::begin(collision_frag), std::end(collision_frag))) },
                    lines, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, vsg::DepthStencilState::create());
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
                const auto repeats = [&](osg::Texture::WrapParameter axis) {
                    return target.mSource && target.mSource->getWrap(axis) == osg::Texture::REPEAT;
                };
                const bool wrapS = repeats(osg::Texture::WRAP_S);
                const bool wrapT = repeats(osg::Texture::WRAP_T);
                const bool depth = format == VK_FORMAT_R32_SFLOAT;
                auto& sampler = mSamplers[{ wrapS, wrapT, depth }];
                if (!sampler)
                {
                    sampler = vsg::Sampler::create();
                    sampler->addressModeU
                        = wrapS ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    sampler->addressModeV
                        = wrapT ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    if (depth)
                    {
                        sampler->minFilter = sampler->magFilter = VK_FILTER_NEAREST;
                        sampler->mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
                    }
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

            void readDepth(osg::State& state, osg::Texture* source)
            {
#ifndef OSG_GLES2_AVAILABLE
                if (auto* object = source ? source->getTextureObject(state.getContextID()) : nullptr)
                {
                    GLint previous = 0, w = 0, h = 0;
                    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
                    glBindTexture(GL_TEXTURE_2D, object->id());
                    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
                    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
                    if (w > 0 && h > 0)
                    {
                        glGetTexImage(
                            GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, stage(mDepth, w, h, VK_FORMAT_R32_SFLOAT));
                        glBindTexture(GL_TEXTURE_2D, previous);
                        if (!std::exchange(mLoggedLayer, true))
                            Log(Debug::Verbose) << "VSG legacy depth target: " << w << "x" << h;
                        return;
                    }
                    glBindTexture(GL_TEXTURE_2D, previous);
                }
#endif
                glReadPixels(0, 0, mExtent.width, mExtent.height, GL_DEPTH_COMPONENT, GL_FLOAT,
                    stage(mDepth, mExtent.width, mExtent.height, VK_FORMAT_R32_SFLOAT));
                if (!std::exchange(mLoggedLayer, true))
                    Log(Debug::Verbose) << "VSG legacy depth from actor camera";
            }

            void importTarget(osg::State& state, Texture& target)
            {
                // Live render targets have no CPU image. Read their actual storage,
                // which may differ from the logical viewport size.
#ifndef OSG_GLES2_AVAILABLE
                auto* object = target.mSource->getTextureObject(state.getContextID());
                if (!object)
                    return;
                GLint previous = 0, width = 0, height = 0;
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
                glBindTexture(GL_TEXTURE_2D, object->id());
                glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
                glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
                if (width > 0 && height > 0)
                {
                    PixelPack pack(state);
                    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, stage(target, width, height));
                    if (!std::exchange(mLoggedTarget, true))
                        Log(Debug::Verbose) << "VSG UI render target: " << width << "x" << height;
                }
                glBindTexture(GL_TEXTURE_2D, previous);
#else
                throw std::runtime_error("Importing legacy UI render targets needs desktop OpenGL");
#endif
            }

            Texture& texture(osg::State& state, osg::Texture2D* source)
            {
                if (!source)
                    return mWhite;
                auto& target = mTextures[source];
                if (target.mLastFrame == mFrame)
                    return target;
                target.mLastFrame = mFrame;
                target.mSource = source;
                const auto* image = source->getImage();
                if (!image || !image->data())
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
                    else
                        importTarget(state, target);
                    return target;
                }
                const bool dynamic = source->getDataVariance() == osg::Object::DYNAMIC;
                if (!dynamic && target.mPixels == image && target.mRevision == image->getModifiedCount())
                    return target;
                target.mPixels = image;
                target.mRevision = image->getModifiedCount();
                const auto w = static_cast<uint32_t>(image->s());
                const auto h = static_cast<uint32_t>(image->t());
                if (!w || !h)
                    return mWhite;
                if (image->getPixelFormat() == GL_RGBA && image->getDataType() == GL_UNSIGNED_BYTE
                    && image->getRowStepInBytes() == w * 4)
                {
                    std::memcpy(stage(target, w, h), image->data(), size_t(w) * h * 4);
                    if (dynamic && !std::exchange(mLoggedVideo, true))
                        Log(Debug::Verbose) << "VSG UI dynamic image: " << w << "x" << h;
                }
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

            void prepare(osg::State& state, std::span<const MyGUIPlatform::Batch> batches, VkExtent2D extent,
                const VsgScene* scene, unsigned slot, bool uiOnly) override
            {
                auto& staging = mSlots.at(slot);
                staging.mDescriptors.clear();
                mBuffer = staging.mBuffer;
                ++mFrame;
                mExtent = extent;
                mUploads.clear();
                mDraws.clear();
                constexpr uint32_t white = 0xffffffff;
                constexpr Vertex background[]
                    = { { -1, -1, 0, white, 0, 0 }, { 1, -1, 0, white, 1, 0 }, { 1, 1, 0, white, 1, 1 },
                          { 1, 1, 0, white, 1, 1 }, { -1, 1, 0, white, 0, 1 }, { -1, -1, 0, white, 0, 0 } };
                size_t bytes = sizeof(background);
                for (const auto& batch : batches)
                    bytes += batch.mVertexCount * sizeof(Vertex);
                mBytes.resize(bytes);
                std::memcpy(mBytes.data(), background, sizeof(background));
                if (!mWhite.mImage)
                    std::memset(stage(mWhite, 1, 1), 255, 4);
                mLayer = scene && scene->legacyVisible();
                const bool importBackground = !scene && !uiOnly;
                if (importBackground || mLayer)
                {
                    PixelPack pack(state);
                    glReadPixels(0, 0, extent.width, extent.height, GL_RGBA, GL_UNSIGNED_BYTE,
                        stage(mWorld, extent.width, extent.height));
                    staging.mDescriptors.push_back(mWorld.mDescriptor);
                    if (mLayer)
                    {
                        readDepth(state, scene->depth());
                        staging.mDescriptors.push_back(mDepth.mDescriptor);
                    }
                    else
                        mDraws.push_back({ Blend::Opaque, mWorld.mDescriptor->vk(mContext->deviceID), 0, 6 });
                }
                mLineCount = 0;
                if (scene && !scene->lines().empty())
                {
                    const auto lines = scene->lines();
                    mLineCount = static_cast<uint32_t>(lines.size());
                    mLineOffset = mBytes.size();
                    mBytes.resize(mLineOffset + lines.size_bytes());
                    std::memcpy(mBytes.data() + mLineOffset, lines.data(), lines.size_bytes());
                    const auto camera = scene->camera();
                    mViewProjection
                        = vsg::mat4(camera->projectionMatrix->transform() * camera->viewMatrix->transform());
                    if (!std::exchange(mLoggedLines, true))
                        Log(Debug::Verbose) << "VSG collision edges: " << mLineCount / 2;
                }
                uint32_t first = 6;
                for (const auto& batch : batches)
                {
                    if (!batch.mVertexCount || !batch.mArray)
                        continue;
                    auto& image = texture(state, batch.mTexture.get());
                    if (!image.mDescriptor)
                        continue;
                    const size_t size = batch.mVertexCount * sizeof(Vertex);
                    if (size > batch.mArray->getTotalDataSize())
                        throw std::runtime_error("UI batch exceeds its vertex array");
                    std::memcpy(mBytes.data() + first * sizeof(Vertex), batch.mArray->getDataPointer(), size);
                    const auto count = static_cast<uint32_t>(batch.mVertexCount);
                    staging.mDescriptors.push_back(image.mDescriptor);
                    mDraws.push_back({ blendMode(batch), image.mDescriptor->vk(mContext->deviceID), first, count });
                    first += count;
                }
                std::erase_if(mTextures, [&](const auto& pair) { return pair.second.mLastFrame + 3 < mFrame; });
                if (!mBuffer || mBuffer->size < mBytes.size())
                    mBuffer = vsg::createBufferAndMemory(mContext->device.get(), mBytes.size() + 65536,
                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE,
                        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
                staging.mBuffer = mBuffer;
                mBuffer->getDeviceMemory(mContext->deviceID)->copy(0, mBytes.size(), mBytes.data());
                if (first > 6 && !std::exchange(mLoggedUi, true))
                    Log(Debug::Info) << "VSG UI: " << mDraws.size() - (importBackground ? 1 : 0) << " batches, "
                                     << first - 6 << " vertices";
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

            void draw(vsg::CommandBuffer& cmd, bool beforeScene) const
            {
                if (beforeScene && !mLayer)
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
                const uint32_t flags[] = { mSrgb, SceneUtil::AutoDepth::isReversed() ? 1u : 0u };
                vkCmdPushConstants(cmd.vk(), layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(flags), flags);
                if (beforeScene)
                {
                    vkCmdBindPipeline(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, mLayerPipeline->vk(0));
                    const VkDescriptorSet sets[]
                        = { mWorld.mDescriptor->vk(cmd.deviceID), mDepth.mDescriptor->vk(cmd.deviceID) };
                    vkCmdBindDescriptorSets(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 2, sets, 0, nullptr);
                    vkCmdDraw(cmd.vk(), 6, 1, 0, 0);
                    return;
                }
                if (mLineCount)
                {
                    vkCmdBindPipeline(cmd.vk(), VK_PIPELINE_BIND_POINT_GRAPHICS, mLinesPipeline->vk(0));
                    vkCmdPushConstants(
                        cmd.vk(), layout, VK_SHADER_STAGE_VERTEX_BIT, 16, sizeof(mViewProjection), &mViewProjection);
                    vkCmdBindVertexBuffers(cmd.vk(), 0, 1, &buffer, &mLineOffset);
                    vkCmdDraw(cmd.vk(), mLineCount, 1, 0, 0);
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
            scene->attach(
                graphs, *render, UiCommand::create([renderer](vsg::CommandBuffer& cmd) { renderer->draw(cmd, true); }));
        }
        render->addChild(UiCommand::create([renderer](vsg::CommandBuffer& cmd) { renderer->draw(cmd, false); }));
        graphs.mMain.addChild(render);
        return renderer;
    }
}
