#include "vsgwindow.hpp"
#include "vsgviews.hpp"

#include "localmap.hpp"
#include "screenshotmanager.hpp"
#include "vsgdiagnostics.hpp"
#include "vsgframe.hpp"
#include "vsgpreviews.hpp"
#include "vsgscene.hpp"
#include "vsgui.hpp"

#include <components/debug/debuglog.hpp>
#include <components/misc/streamingprofile.hpp>
#include <components/myguiplatform/uibatch.hpp>
#include <components/sdlutil/display.hpp>
#include <components/sdlutil/sdlvideowrapper.hpp>
#include <components/settings/values.hpp>

#include <vsg/app/CommandGraph.h>
#include <vsg/app/CompileManager.h>
#include <vsg/app/RenderGraph.h>
#include <vsg/app/View.h>
#include <vsg/app/Viewer.h>
#include <vsg/app/WindowAdapter.h>
#include <vsg/commands/Command.h>
#include <vsg/commands/Commands.h>
#include <vsg/core/Exception.h>
#include <vsg/nodes/StateGroup.h>
#include <vsg/nodes/VertexIndexDraw.h>
#include <vsg/state/BindDescriptorSet.h>
#include <vsg/state/Buffer.h>
#include <vsg/state/DescriptorImage.h>
#include <vsg/vk/CommandBuffer.h>
#include <vsg/vk/Context.h>
#include <vsg/vk/DeviceFeatures.h>
#include <vsg/vk/Fence.h>
#include <vsg/vk/PhysicalDevice.h>
#include <vsg/vk/Surface.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace MWRender
{
    namespace
    {
        using NativeWindow = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;

        void checkSDL(bool ok, const char* operation)
        {
            if (!ok)
                throw std::runtime_error(std::string(operation) + ": " + SDL_GetError());
        }

        NativeWindow createWindow(bool smokeTest, bool capture)
        {
            const auto& video = Settings::video();
            const int width = smokeTest && !capture ? 640 : video.mResolutionX.get();
            const int height = smokeTest && !capture ? 480 : video.mResolutionY.get();
            SDL_WindowFlags flags
                = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
            if (!smokeTest && !video.mWindowBorder)
                flags |= SDL_WINDOW_BORDERLESS;
            NativeWindow window(
                SDL_CreateWindow("Project Numidium - Vulkan preview", width, height, flags), SDL_DestroyWindow);
            checkSDL(window != nullptr, "Creating the SDL Vulkan window");
            const int center = SDL_WINDOWPOS_CENTERED_DISPLAY(SDLUtil::displayId(video.mScreen));
            SDL_SetWindowPosition(window.get(), center, center);
            if (!smokeTest)
            {
                const Settings::WindowMode mode = video.mWindowMode;
                if (mode == Settings::WindowMode::Fullscreen || mode == Settings::WindowMode::WindowedFullscreen)
                    checkSDL(
                        SDLUtil::enterFullscreen(window.get(), width, height, mode == Settings::WindowMode::Fullscreen),
                        "Setting fullscreen mode");
                else
                    SDLUtil::restoreWindow(window.get(), width, height, true);
            }
            checkSDL(SDL_ShowWindow(window.get()), "Showing the Vulkan window");
            SDL_SyncWindow(window.get());
            return window;
        }

        VkExtent2D pixelSize(SDL_Window* window)
        {
            int width = 0;
            int height = 0;
            checkSDL(SDL_GetWindowSizeInPixels(window, &width, &height), "Reading framebuffer size");
            return { static_cast<uint32_t>(width), static_cast<uint32_t>(height) };
        }

        VkPresentModeKHR presentMode(SDLUtil::VSyncMode mode)
        {
            if (mode == SDLUtil::VSyncMode::Disabled)
                return VK_PRESENT_MODE_IMMEDIATE_KHR;
            if (mode == SDLUtil::VSyncMode::Adaptive)
                return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
            return VK_PRESENT_MODE_FIFO_KHR;
        }

        vsg::ref_ptr<vsg::WindowAdapter> createSurface(
            SDL_Window* window, bool hasScene, bool capture, bool client = false)
        {
            Uint32 count = 0;
            const auto* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
            checkSDL(extensions != nullptr, "Querying Vulkan instance extensions");
            const auto traits = vsg::WindowTraits::create();
            const auto extent = pixelSize(window);
            if (hasScene)
                traits->vulkanVersion = VK_API_VERSION_1_1;
            if (capture)
                traits->swapchainPreferences.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            if (client)
                traits->swapchainPreferences.surfaceFormat.format = VK_FORMAT_B8G8R8A8_UNORM;
            traits->width = extent.width;
            traits->height = extent.height;
            traits->instanceExtensionNames.assign(extensions, extensions + count);
            traits->swapchainPreferences.presentMode = presentMode(Settings::video().mVsyncMode);

            const auto instance
                = vsg::Instance::create(traits->instanceExtensionNames, traits->requestedLayers, traits->vulkanVersion);
            VkSurfaceKHR handle = VK_NULL_HANDLE;
            checkSDL(SDL_Vulkan_CreateSurface(window, instance->vk(), nullptr, &handle), "Creating Vulkan surface");
            // Surface owns the VkSurfaceKHR. The native SDL window must outlive it.
            const auto surface = vsg::Surface::create(handle, instance.get());
            auto adapter = vsg::WindowAdapter::create(surface, traits);
            adapter->windowValid = true;
            adapter->windowVisible = true;
            adapter->clearColor() = vsg::vec4(0.035f, 0.085f, 0.14f, 1.f);
            if (hasScene)
            {
                if (!adapter->getOrCreatePhysicalDevice()->getFeatures().textureCompressionBC)
                    throw std::runtime_error("Vulkan rendering of game textures requires BC texture support");
                traits->deviceFeatures = vsg::DeviceFeatures::create();
                traits->deviceFeatures->get().textureCompressionBC = VK_TRUE;
                const auto& available = adapter->getPhysicalDevice()->getFeatures();
                if (client && available.multiDrawIndirect && available.drawIndirectFirstInstance)
                {
                    traits->deviceFeatures->get().multiDrawIndirect = VK_TRUE;
                    traits->deviceFeatures->get().drawIndirectFirstInstance = VK_TRUE;
                    const auto physical = adapter->getPhysicalDevice();
                    const auto& limits = physical->getProperties().limits;
                    // A page table uses 24 sets of four of textures alongside three environment samplers.
                    if (!std::getenv("NUMIDIUM_VSG_BOUND_MATERIALS") && limits.maxPerStageDescriptorSamplers >= 99
                        && limits.maxDescriptorSetSamplers >= 99 && limits.maxPerStageDescriptorSampledImages >= 99
                        && limits.maxDescriptorSetSampledImages >= 99 && limits.maxPerStageResources >= 102
                        && physical->supportsDeviceExtension(VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME)
                        && physical->supportsDeviceExtension(VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME)
                        && physical
                               ->getFeatures<VkPhysicalDeviceDescriptorIndexingFeaturesEXT,
                                   VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES_EXT>()
                               .shaderSampledImageArrayNonUniformIndexing)
                    {
                        traits->deviceExtensionNames.push_back(VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME);
                        traits->deviceExtensionNames.push_back(VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME);
                        traits->deviceFeatures
                            ->get<VkPhysicalDeviceDescriptorIndexingFeaturesEXT,
                                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES_EXT>()
                            .shaderSampledImageArrayNonUniformIndexing
                            = VK_TRUE;
                    }
                }
            }
            adapter->getOrCreateSwapchain();
            const auto& device = adapter->getPhysicalDevice()->getProperties();
            Log(Debug::Info) << "VSG device: " << device.deviceName << ", Vulkan "
                             << VK_VERSION_MAJOR(device.apiVersion) << '.' << VK_VERSION_MINOR(device.apiVersion)
                             << ", swapchain " << adapter->extent2D().width << 'x' << adapter->extent2D().height
                             << ", images " << adapter->numFrames();
            return adapter;
        }

        // Viewer::recordAndSubmit and present discard VkResult. Check each queue operation
        // explicitly so a failed presentation cannot count as a successful frame.
        void acquireFrame(vsg::Viewer& viewer)
        {
            if (!viewer.advanceToNextFrame())
                throw std::runtime_error("VSG could not acquire the next swapchain image");
            viewer.handleEvents();
            viewer.update();
        }

        bool presentFrame(vsg::Viewer& viewer)
        {
            acquireFrame(viewer);
            for (auto& task : viewer.recordAndSubmitTasks)
            {
                for (auto& graph : task->commandGraphs)
                    graph->reset();
                auto stamp = vsg::ref_ptr<vsg::FrameStamp>(viewer.getFrameStamp());
                const auto result = task->submit(stamp);
                if (result != VK_SUCCESS)
                    throw vsg::Exception{ "Vulkan queue submission failed (" + std::to_string(result) + ")", result };
            }
            for (auto& presentation : viewer.presentations)
            {
                const VkResult result = presentation->present();
                if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR)
                    return false;
                if (result != VK_SUCCESS)
                    throw vsg::Exception{ "Vulkan presentation failed", result };
            }
            return true;
        }

        bool pollEvents()
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
                    || (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE))
                    return false;
            }
            return true;
        }

        // Read back the presented RGB for screenshots and regressions. Window captures
        // through the compositor can miss the Vulkan presentation surface.
        class Capture : public vsg::Inherit<vsg::Command, Capture>
        {
            vsg::ref_ptr<vsg::Window> mWindow;
            vsg::ref_ptr<vsg::Buffer> mBuffer;
            VkExtent2D mSize;
            SDL_PixelFormat mFormat;

        public:
            explicit Capture(vsg::ref_ptr<vsg::Window> window)
                : mWindow(window)
                , mSize(window->extent2D())
            {
                switch (window->surfaceFormat().format)
                {
                    case VK_FORMAT_B8G8R8A8_UNORM:
                    case VK_FORMAT_B8G8R8A8_SRGB:
                        mFormat = SDL_PIXELFORMAT_BGRX32;
                        break;
                    case VK_FORMAT_R8G8B8A8_UNORM:
                    case VK_FORMAT_R8G8B8A8_SRGB:
                        mFormat = SDL_PIXELFORMAT_RGBX32;
                        break;
                    default:
                        throw std::runtime_error("Unsupported Vulkan capture format");
                }
                mBuffer = vsg::createBufferAndMemory(window->getDevice().get(), 4ull * mSize.width * mSize.height,
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE,
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            }

            void record(vsg::CommandBuffer& command) const override
            {
                if (!mBuffer)
                    return;
                if (mWindow->extent2D().width != mSize.width || mWindow->extent2D().height != mSize.height)
                    throw std::runtime_error("Window changed size before Vulkan readback");
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.image = mWindow->imageView(mWindow->imageIndex())->image->vk(command.deviceID);
                barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(command.vk(), VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
                VkBufferImageCopy region{};
                region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                region.imageExtent = { mSize.width, mSize.height, 1 };
                vkCmdCopyImageToBuffer(
                    command.vk(), barrier.image, barrier.newLayout, mBuffer->vk(command.deviceID), 1, &region);
                std::swap(barrier.oldLayout, barrier.newLayout);
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                barrier.dstAccessMask = 0;
                VkMemoryBarrier host{};
                host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
                host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
                vkCmdPipelineBarrier(command.vk(), VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
                    &host, 0, nullptr, 1, &barrier);
            }

            void save(const std::filesystem::path& file, const MyGUIPlatform::UiPresenter::Screenshot& screenshot = {})
            {
                // The swapchain is opaque. Never export a material's blend factor as desktop transparency.
                if (!file.empty())
                    std::filesystem::create_directories(file.parent_path());
                const auto path = file.u8string();
                std::shared_ptr<Render::Image> image;
                if (screenshot)
                    image = std::make_shared<Render::Image>(mSize.width, mSize.height);
                auto* memory = mBuffer->getDeviceMemory(mWindow->getDevice()->deviceID);
                void* pixels = nullptr;
                if (memory->map(0, VK_WHOLE_SIZE, 0, &pixels) != VK_SUCCESS)
                    throw std::runtime_error("Vulkan readback failed");
                bool saved = true;
                if (!file.empty())
                {
                    auto* surface = SDL_CreateSurfaceFrom(mSize.width, mSize.height, mFormat, pixels, 4 * mSize.width);
                    saved = surface && SDL_SaveBMP(surface, reinterpret_cast<const char*>(path.c_str()));
                    SDL_DestroySurface(surface);
                }
                if (image)
                    saved = saved
                        && SDL_ConvertPixels(mSize.width, mSize.height, mFormat, pixels, 4 * mSize.width,
                            SDL_PIXELFORMAT_RGBA32, image->mPixels.data(), 4 * mSize.width);
                memory->unmap();
                mBuffer = {};
                checkSDL(saved, "Saving Vulkan frame");
                if (image)
                {
                    // Swapchain alpha may be undefined for an opaque presentation surface.
                    for (std::size_t i = 3; i < image->mPixels.size(); i += 4)
                        image->mPixels[i] = 255;
                    screenshot(std::move(image));
                }
            }
        };

        // The simulation can detach a cell, actor or terrain page before the next
        // swap. Keep the compiled leaves alive until the last consumer finishes.
        struct SceneResources : vsg::Visitor
        {
            std::vector<vsg::ref_ptr<vsg::Node>> mNodes;
            std::vector<vsg::VertexIndexDraw*> mMeshes;
            std::vector<vsg::ImageInfo*> mTextures;
            void apply(vsg::Object& object) override { object.traverse(*this); }
            void apply(vsg::StateGroup& node) override
            {
                mNodes.emplace_back(&node);
                node.traverse(*this);
            }
            void apply(vsg::VertexIndexDraw& mesh) override
            {
                if (mesh.indices && mesh.indices->data
                    && !std::ranges::any_of(mesh.arrays, [](const auto& a) { return a->data && a->data->dynamic(); }))
                    mMeshes.push_back(&mesh);
            }
            void apply(vsg::BindDescriptorSet& bind) override { bind.traverse(*this); }
            void apply(vsg::DescriptorImage& descriptor) override
            {
                for (auto& image : descriptor.imageInfoList)
                    if (image->imageView && image->imageView->image->data)
                        mTextures.push_back(image.get());
            }
            // The transfer worker has copied these immutable sources into
            // staging. Recompiles reuse the device buffers on this client.
            void releaseSources(uint32_t device)
            {
                for (auto* mesh : mMeshes)
                {
                    if (mesh->indices->requiresCopy(device)
                        || std::ranges::any_of(
                            mesh->arrays, [device](const auto& a) { return a->requiresCopy(device); }))
                        continue;
                    mesh->indices->data = {};
                    for (auto& array : mesh->arrays)
                        array->data = {};
                }
                mMeshes.clear();
                for (auto* image : mTextures)
                {
                    auto& data = image->imageView->image->data;
                    if (data && !data->dynamic() && !image->requiresCopy(device))
                        data = {};
                }
                mTextures.clear();
            }
            // VSG visits Commands as a Node, bypassing apply(Command&). Keep its descriptor
            // bindings alive as a unit until the last submission using them has completed.
            void apply(vsg::Commands& commands) override
            {
                mNodes.emplace_back(&commands);
                commands.traverse(*this);
            }
            void apply(vsg::Command& node) override { mNodes.emplace_back(&node); }
        };

        struct TileCopy final : vsg::Inherit<vsg::Command, TileCopy>
        {
            vsg::ref_ptr<vsg::Image> mImage;
            vsg::ref_ptr<vsg::Buffer> mBuffer;
            Render::Image mTile;
            MapCapture::Receive mReceive;

            TileCopy(vsg::Device* device, vsg::ImageView& view, MapCapture::Receive receive)
                : mImage(view.image)
                , mTile(mImage->extent.width, mImage->extent.height)
                , mReceive(std::move(receive))
            {
                mBuffer = vsg::createBufferAndMemory(device, mTile.mPixels.size(),
                    VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE,
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            }

            void record(vsg::CommandBuffer& cmd) const override
            {
                VkImageMemoryBarrier barrier{};
                barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                barrier.image = mImage->vk(cmd.deviceID);
                barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
                barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
                barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(cmd.vk(),
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
                VkBufferImageCopy region{};
                region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                region.imageExtent = mImage->extent;
                vkCmdCopyImageToBuffer(
                    cmd.vk(), barrier.image, barrier.newLayout, mBuffer->vk(cmd.deviceID), 1, &region);
                std::swap(barrier.oldLayout, barrier.newLayout);
                barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
                VkMemoryBarrier host{};
                host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
                host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
                vkCmdPipelineBarrier(cmd.vk(), VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &host, 0, nullptr, 1,
                    &barrier);
            }

            void finish(uint32_t device)
            {
                auto* memory = mBuffer->getDeviceMemory(device);
                void* pixels = nullptr;
                if (memory->map(0, VK_WHOLE_SIZE, 0, &pixels) != VK_SUCCESS)
                    throw std::runtime_error("Vulkan map readback failed");
                // Orthographic tile rows run south to north. The UI and PNG atlas start at the north edge.
                const std::size_t stride = mTile.mWidth * 4;
                for (int y = 0; y < mTile.mHeight; ++y)
                    std::memcpy(mTile.mPixels.data() + y * stride,
                        static_cast<const std::uint8_t*>(pixels) + (mTile.mHeight - 1 - y) * stride, stride);
                memory->unmap();
                mReceive(mTile);
                Log(Debug::Verbose) << "VSG atlas tile captured";
            }
        };

        class ClientPresenter final : public MyGUIPlatform::UiPresenter,
                                      public WorldPresenter,
                                      public SceneCapture,
                                      public MapCapture
        {
            SDL_Window* mWindow = nullptr;
            vsg::ref_ptr<vsg::WindowAdapter> mAdapter;
            vsg::ref_ptr<vsg::Viewer> mViewer;
            vsg::ref_ptr<vsg::CommandGraph> mGraph, mReflection;
            vsg::CommandGraphs mShadows;
            vsg::ref_ptr<vsg::CommandGraph> mUploads;
            VsgPreviews mPreviews;
            std::shared_ptr<UiPass> mPass;
            std::weak_ptr<VsgScene> mActive;
            vsg::ref_ptr<vsg::Group> mDisplayed;

            std::unique_ptr<VsgFrames> mFrames;
            SceneResources mResources;
            std::vector<std::pair<Render::UiTexturePtr, MapCapture::Receive>> mMapRequests;

            void captureTile(Render::UiTexturePtr texture, MapCapture::Receive receive) override
            {
                mMapRequests.emplace_back(std::move(texture), std::move(receive));
            }

            // Compile only changed branches in the contexts that actually consume them.
            // This keeps the render pass, pipeline overrides and view-specific shader mask
            // for maps, reflections, shadow cascades and the first-person view.
            void compileBranches(const std::vector<VsgScene::Change>& changes)
            {
                for (const auto& change : changes)
                {
                    auto branch = vsg::Group::create();
                    branch->addChild(change.mBranch);
                    // Compute runs in the upload graph, outside the filtered graphics views.
                    if (change.mCompute && !change.mCompute->children.empty())
                    {
                        auto compute = mViewer->compileManager->compile(change.mCompute);
                        if (!compute)
                            throw std::runtime_error(compute.message);
                        vsg::updateViewer(*mViewer, compute);
                    }
                    const auto contains = [&](auto&& self, const vsg::Group& parent) -> bool {
                        for (const auto& child : parent.children)
                        {
                            if (child.get() == change.mBranch.get())
                                return true;
                            if (const auto* nested = child->cast<vsg::Group>(); nested && self(self, *nested))
                                return true;
                        }
                        return false;
                    };
                    auto result = mViewer->compileManager->compile(branch, [&](vsg::Context& context) {
                        const auto view = context.view.ref_ptr();
                        if (!view || !contains(contains, *view))
                            return false;
                        context.mask = view->mask;
                        return true;
                    });
                    if (!result)
                        throw std::runtime_error(result.message);
                    vsg::updateViewer(*mViewer, result);
                }
                Log(Debug::Verbose) << "VSG incremental compile: " << changes.size() << " branches";
            }

            std::future<void> configure(VsgScene* scene, bool rebuild, std::vector<VsgScene::Change> changes = {})
            {
                if (rebuild)
                    mFrames->drain();
                mFrames->retire(std::move(mResources.mNodes));
                mResources.mNodes.clear();
                if (rebuild)
                {
                    mGraph->children.clear();
                    mReflection->children.clear();
                    for (auto& shadow : mShadows)
                        shadow->children.clear();
                    mUploads->children.clear();
                    mFrames->attach(*mUploads, VsgFrames::TimestampPoint::Start);
                    mPass
                        = addUiPass(*mAdapter, *mUploads, { *mGraph, *mReflection, mShadows, *mFrames }, scene, mPreviews, mPass);
                    mFrames->attach(*mUploads, VsgFrames::TimestampPoint::Prepared);
                    mFrames->attach(*mShadows.back(), VsgFrames::TimestampPoint::Shadows);
                    mFrames->attach(*mReflection, VsgFrames::TimestampPoint::Reflection);
                    mFrames->attach(*mGraph, VsgFrames::TimestampPoint::Rendered);
                    // Compile contexts are specific to the set of views.
                    mViewer->compileManager = {};
                }
                if (mViewer->recordAndSubmitTasks.empty())
                {
                    vsg::CommandGraphs graphs{ mUploads };
                    graphs.insert(graphs.end(), mShadows.begin(), mShadows.end());
                    graphs.push_back(mReflection);
                    graphs.push_back(mGraph);
                    mViewer->assignRecordAndSubmitTaskAndPresentation(graphs);
                }
                if (mViewer->presentations.empty() || mViewer->recordAndSubmitTasks.empty())
                    throw std::runtime_error("VSG did not configure client presentation");
                if (mDisplayed.get() != (scene ? scene->root().get() : nullptr))
                    Log(Debug::Verbose) << "VSG client scene: "
                                        << (!scene                     ? "interface"
                                                   : scene->exterior() ? "live exterior"
                                                                       : "live interior");
                mDisplayed = scene ? scene->root() : vsg::ref_ptr<vsg::Group>{};
                // The detached frame graph is read-only until the compile finishes.
                // UI staging uses a separate context and does not mutate graph topology.
                return std::async(std::launch::async, [this, rebuild, changes = std::move(changes)] {
                    Misc::StreamingProfile profile(rebuild ? "renderer.rebuild" : "renderer.compileBranches");
                    if (!rebuild)
                        compileBranches(changes);
                    else if (const auto result = mViewer->compile(); !result)
                        throw std::runtime_error(result.message);
                    mReflection->accept(mResources);
                    for (auto& shadow : mShadows)
                        shadow->accept(mResources);
                    mGraph->accept(mResources);
                    mUploads->accept(mResources);
                });
            }
            // A latency-sensitive client waits for the previous submission before
            // sampling SDL, rather than queuing another frame of stale input.
            bool mSingleFrame = std::getenv("NUMIDIUM_VSG_LOW_LATENCY") != nullptr;
            bool mProfile = std::getenv("NUMIDIUM_VSG_PROFILE") != nullptr;
            std::chrono::steady_clock::time_point mInputTime{};
            double mInputTotal = 0;
            unsigned mInputSamples = 0;

            VsgFrames::Result mResult;
            std::shared_future<void> mRecording;
            std::chrono::steady_clock::time_point mPacketInput{};

            void joinRecording()
            {
                if (!mRecording.valid())
                    return;
                auto completed = std::exchange(mRecording, {});
                completed.get();
                mRebuild = mResult.mRebuild;
                if (!mRebuild)
                {
                    measureInput();
                    mPerformance.presented(mResult.mPresented);
                    mFrames->publish(mPerformance);
                }
                mResources.releaseSources(mAdapter->getDevice()->deviceID);
            }

            void beforeInput() override
            {
                if (mSingleFrame)
                {
                    joinRecording();
                    mFrames->drain();
                }
                if (mProfile)
                    mInputTime = std::chrono::steady_clock::now();
            }

            void measureInput()
            {
                if (!mProfile || mPacketInput == std::chrono::steady_clock::time_point{})
                    return;
                const auto elapsed = mResult.mPresented - mPacketInput;
                mInputTotal += std::chrono::duration<double, std::milli>(elapsed).count();
                if (++mInputSamples == 120)
                    reportInput();
            }

            void reportInput()
            {
                if (!mInputSamples)
                    return;
                Log(Debug::Info) << "VSG input to present mean ms: " << mInputTotal / mInputSamples
                                 << " samples=" << mInputSamples << " max frames in flight=" << (mSingleFrame ? 1 : 2);
                mInputSamples = 0;
                mInputTotal = 0;
            }

            std::vector<MyGUIPlatform::Batch> mBatches;
            bool mRebuild = false;
            SDLUtil::VSyncMode mSync = Settings::video().mVsyncMode;
            std::deque<Screenshot> mPendingScreenshots;
            Screenshot mSceneCapture;
            std::filesystem::path mScreenshots;
            std::set<unsigned> mTestFrames;
            unsigned mFrame = 0;
            unsigned mWorldFrame = 0;
            const bool mCaptureWorldOnly = std::getenv("NUMIDIUM_VSG_CAPTURE_WORLD_ONLY") != nullptr;

        public:
            explicit ClientPresenter(std::filesystem::path screenshots)
                : mScreenshots(std::move(screenshots))
            {
                if (const char* frames = std::getenv("NUMIDIUM_VSG_CAPTURE_FRAMES"))
                {
                    std::istringstream stream(frames);
                    unsigned frame;
                    while (stream >> frame)
                    {
                        mTestFrames.insert(frame);
                        if (stream.get() != ',')
                            break;
                    }
                }
            }

            ~ClientPresenter() override
            {
                if (mRecording.valid())
                {
                    try
                    {
                        joinRecording();
                    }
                    catch (const vsg::Exception& e)
                    {
                        Log(Debug::Error) << "VSG last submission failed " << e.message;
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Error) << "VSG last submission failed " << e.what();
                    }
                }
                reportInput();
                if (mViewer)
                    mViewer->deviceWaitIdle();
            }

            std::shared_ptr<WorldLayer> prepareWorld(Resource::ResourceSystem& resources,
                const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior,
                std::string_view suffix) override
            {
                const auto& limits = mAdapter->getPhysicalDevice()->getProperties().limits;
                PFN_vkCmdDrawIndexedIndirectCountKHR drawCount = nullptr;
                for (std::string_view extension : mAdapter->traits()->deviceExtensionNames)
                    if (extension == VK_KHR_DRAW_INDIRECT_COUNT_EXTENSION_NAME)
                        drawCount = reinterpret_cast<PFN_vkCmdDrawIndexedIndirectCountKHR>(
                            vkGetDeviceProcAddr(mAdapter->getDevice()->vk(), "vkCmdDrawIndexedIndirectCountKHR"));
                return std::make_shared<VsgScene>(resources, cell, interior, suffix, mAdapter->extent2D(),
                    mAdapter->surfaceFormat().format,
                    !std::getenv("NUMIDIUM_VSG_DIRECT")
                        && (mAdapter->getPhysicalDevice()->getQueueFamilyProperties().at(mGraph->queueFamily).queueFlags
                            & VK_QUEUE_COMPUTE_BIT),
                    mAdapter->traits()->deviceFeatures->get().multiDrawIndirect
                        && limits.maxPerStageDescriptorStorageBuffers >= 6 && limits.maxDescriptorSetStorageBuffers >= 6
                        && limits.maxDrawIndirectCount >= 32 && !std::getenv("NUMIDIUM_VSG_DIRECT_PAGES"),
                    drawCount, mAdapter->getPhysicalDevice()->vk());
            }

            void setEffects(std::shared_ptr<Render::SceneSource> effects) override
            {
                if (auto scene = mActive.lock())
                    scene->setEffects(std::move(effects));
            }

            void showWorld(const std::shared_ptr<WorldLayer>& layer) override
            {
                mActive = std::dynamic_pointer_cast<VsgScene>(layer);
            }

            void writeHierarchy(const Render::HierarchySnapshot& snapshot, const std::filesystem::path& file) override
            {
                writeVsgHierarchy(snapshot, file);
            }

            bool captureScene(Screenshot callback) override
            {
                if (mActive.expired() || (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MINIMIZED))
                    return false;
                mSceneCapture = std::move(callback);
                return true;
            }

            void capture(Screenshot callback) override { mPendingScreenshots.push_back(std::move(callback)); }

            void initialize(SDL_Window* window) override
            try
            {
                mWindow = window;
                mAdapter = createSurface(window, true, true, true);
                mPerformance.mDevice = mAdapter->getPhysicalDevice()->getProperties().deviceName;
                mViewer = vsg::Viewer::create();
                mViewer->addWindow(mAdapter);
                mGraph = vsg::CommandGraph::create(mAdapter);
                mUploads = vsg::CommandGraph::create(mAdapter);
                mReflection = vsg::CommandGraph::create(mAdapter);
                for (int i = VsgFrames::Shadow; i < VsgFrames::Reflection; ++i)
                {
                    auto shadow = vsg::CommandGraph::create(mAdapter);
                    shadow->submitOrder = i;
                    mShadows.push_back(shadow);
                }
                mUploads->submitOrder = VsgFrames::Upload;
                mReflection->submitOrder = VsgFrames::Reflection;
                mFrames = std::make_unique<VsgFrames>(*mAdapter, mGraph->queueFamily);
                configure(nullptr, true).get();
                if (SDL_GL_GetCurrentContext())
                    throw std::runtime_error("Unexpected OpenGL context on Vulkan client thread");
                Log(Debug::Info) << "VSG client UI ready with native Vulkan targets";
            }
            catch (const vsg::Exception& error)
            {
                throw std::runtime_error("VSG UI initialization: " + error.message);
            }

            void draw(std::span<const MyGUIPlatform::Batch> batches) override
            {
                mBatches.insert(mBatches.end(), batches.begin(), batches.end());
            }

            bool ownsWorld() const override
            {
                auto scene = mActive.lock();
                return scene != nullptr;
            }

            void present(Render::FrameTime frameTime, bool uiOnly) override
            try
            {
                joinRecording();
                const auto size = pixelSize(mWindow);
                if (!size.width || !size.height || (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MINIMIZED))
                {
                    mBatches.clear();
                    return;
                }
                if (mSync != Settings::video().mVsyncMode.get())
                {
                    mSync = Settings::video().mVsyncMode;
                    mAdapter->traits()->swapchainPreferences.presentMode = presentMode(mSync);
                    mRebuild = true;
                }
                if (mRebuild || size.width != mAdapter->extent2D().width || size.height != mAdapter->extent2D().height)
                {
                    mFrames->drain();
                    mAdapter->updateExtents(size.width, size.height);
                    mAdapter->resize();
                    mRebuild = false;
                    Log(Debug::Verbose) << "VSG UI resize: " << size.width << "x" << size.height;
                }
                const auto slot = mFrames->begin(mPerformance.mFrames, mPerformance.mDetailed, mEffectMetrics);
                auto* stats = mPerformance.mDetailed || mPerformance.mResources ? &mPerformance : nullptr;
                if (stats)
                {
                    stats->mWidth = mAdapter->extent2D().width;
                    stats->mHeight = mAdapter->extent2D().height;
                    stats->mPages = {};
                    stats->mModels = {};
                    stats->mCascadeCount = stats->mCascadeHits = stats->mTerrain = stats->mTextures = 0;
                    stats->mReflectionCoverage = 0;
                }
                const auto scene = uiOnly && !mSceneCapture ? nullptr : mActive.lock();
                auto changes = scene ? scene->updateScene(frameTime) : std::vector<VsgScene::Change>{};
                if (scene)
                    for (auto& request : mMapRequests)
                        mBatches.push_back({ .mTexture = request.first });
                const bool previewsChanged = mPreviews.update(*mAdapter, scene.get(), mBatches, frameTime.mFrame);
                // A scene thumbnail should not inherit the menu's monochrome overlay.
                std::optional<Render::LightingProfile> captureProfile;
                if (mSceneCapture && mLightingProfile.mMonochromeTint)
                    captureProfile.emplace(mLightingProfile).mMonochromeTint.reset();
                const bool passesChanged = scene
                    && scene->prepareEffects(mAdapter->extent2D(), mPreviews.needsMap(), slot,
                        captureProfile ? *captureProfile : mLightingProfile, mEffectsChain, frameTime.mReference, stats);
                mFrames->mark(VsgFrames::Scene);
                const bool rebuild
                    = passesChanged || previewsChanged || mDisplayed.get() != (scene ? scene->root().get() : nullptr);
                std::future<void> compile;
                if (!changes.empty() || rebuild)
                    compile = configure(scene.get(), rebuild, std::move(changes));
                if (mSceneCapture)
                    mBatches.clear();
                mPass->prepare(mBatches, mAdapter->extent2D(), scene.get(), slot);
                mBatches.clear();
                mFrames->mark(VsgFrames::Ui);
                if (compile.valid())
                    compile.get();
                mFrames->mark(VsgFrames::Compile);
                const auto commands = mGraph->children.size();
                std::vector<vsg::ref_ptr<TileCopy>> copies;
                if (scene)
                {
                    for (auto& [tile, receive] : mMapRequests)
                    {
                        auto view = mPreviews.find(tile.get());
                        if (!view)
                            throw std::runtime_error("Missing requested map tile");
                        auto copy = TileCopy::create(mAdapter->getDevice().get(), *view, std::move(receive));
                        mGraph->addChild(copy);
                        copies.push_back(copy);
                    }
                    mMapRequests.clear();
                }
                vsg::ref_ptr<Capture> capture;
                // Loading frames depend on IO and can outnumber the entire gameplay test.
                ++mFrame;
                if (scene)
                    ++mWorldFrame;
                const auto captureFrame = mCaptureWorldOnly ? mWorldFrame : mFrame;
                const bool test = (!mCaptureWorldOnly || scene) && mTestFrames.contains(captureFrame);
                if (test || !mPendingScreenshots.empty() || mSceneCapture)
                {
                    capture = Capture::create(mAdapter);
                    mGraph->addChild(capture);
                }
                acquireFrame(*mViewer);
                mFrames->mark(VsgFrames::Acquire);
                const bool readback = capture.valid() || !copies.empty();
                mPacketInput
                    = scene && !mSceneCapture ? std::exchange(mInputTime, {}) : std::chrono::steady_clock::time_point{};
                mRecording = mFrames->enqueue({ vsg::ref_ptr<vsg::FrameStamp>(mViewer->getFrameStamp()),
                                                  mViewer->recordAndSubmitTasks, mViewer->presentations, readback },
                    mResult);
                if (scene)
                    scene->seal(mRecording);
                // An ordinary world packet can overlap input, AI, scripting and physics.
                // Readbacks and loading/UI-only frames have synchronous consumers.
                if (scene && !readback && !mSingleFrame)
                    return;
                joinRecording();
                for (auto& copy : copies)
                    copy->finish(mAdapter->getDevice()->deviceID);
                mGraph->children.resize(commands);
                if (capture)
                {
                    const auto path = test ? mScreenshots / ("vsg-ui-" + std::to_string(captureFrame) + ".bmp")
                                           : std::filesystem::path{};
                    // A save renders an extra frame without the HUD. Keep normal
                    // screenshot requests queued for the next presented UI frame.
                    auto callback = std::exchange(mSceneCapture, {});
                    if (!callback && !mPendingScreenshots.empty())
                    {
                        callback = std::move(mPendingScreenshots.front());
                        mPendingScreenshots.pop_front();
                    }
                    capture->save(path, callback);
                    if (test)
                        Log(Debug::Verbose) << "VSG captured UI frame " << captureFrame;
                }
            }
            catch (const vsg::Exception& error)
            {
                throw std::runtime_error("VSG client presentation: " + error.message);
            }
        };

        void render(SDL_Window* window, const VsgOptions& options)
        {
            const bool smokeTest = options.mSmokeTest;
            if (!options.mCamera.empty() && options.mCell.empty())
                throw std::runtime_error("--vsg-camera requires --start with an interior cell");
            auto adapter = createSurface(window, !options.mCell.empty(), smokeTest && !options.mCell.empty());
            std::unique_ptr<VsgScene> scene;
            vsg::ref_ptr<vsg::View> view;
            if (!options.mCell.empty())
            {
                scene = std::make_unique<VsgScene>(options, adapter->extent2D(), adapter->surfaceFormat().format);
                view = sceneView(scene->camera(), unshadowedView(scene->root()));
            }
            auto viewer = vsg::Viewer::create();
            viewer->addWindow(adapter);
            auto graph = vsg::CommandGraph::create(adapter, vsg::RenderGraph::create(adapter, view));
            vsg::ref_ptr<Capture> capture;
            if (scene && smokeTest)
            {
                capture = Capture::create(adapter);
                graph->addChild(capture);
            }
            viewer->assignRecordAndSubmitTaskAndPresentation({ graph });
            if (viewer->presentations.empty() || viewer->recordAndSubmitTasks.empty())
                throw std::runtime_error("VSG did not configure presentation");
            if (const auto result = viewer->compile(); !result)
                throw vsg::Exception{ result.message, result.result };

            const auto initialSize = adapter->extent2D();
            const auto start = SDL_GetTicks();
            auto previous = start;
            unsigned frames = 0;
            bool rebuild = false;
            while (pollEvents())
            {
                if (smokeTest && SDL_GetTicks() - start > 15000)
                    throw std::runtime_error("VSG smoke test timed out");
                const auto extent = pixelSize(window);
                if (extent.width == 0 || extent.height == 0
                    || (SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)))
                {
                    SDL_WaitEventTimeout(nullptr, 100);
                    continue;
                }

                if (rebuild || extent.width != adapter->extent2D().width || extent.height != adapter->extent2D().height)
                {
                    adapter->updateExtents(extent.width, extent.height);
                    adapter->resize();
                    rebuild = false;
                    Log(Debug::Info) << "VSG resize: " << adapter->extent2D().width << 'x'
                                     << adapter->extent2D().height;
                }
                if (scene)
                {
                    const auto now = SDL_GetTicks();
                    scene->update(std::min(0.1, static_cast<double>(now - previous) / 1000.0));
                    previous = now;
                }
                if (!presentFrame(*viewer))
                {
                    rebuild = true;
                    continue;
                }
                if (!smokeTest)
                    continue;
                if (capture)
                {
                    viewer->deviceWaitIdle();
                    capture->save(options.mScreenshots / "vsg-interior.bmp");
                    capture = nullptr;
                }
                ++frames;
                if (frames == 3)
                {
                    checkSDL(SDL_SetWindowSize(
                                 window, initialSize.width == 800 ? 640 : 800, initialSize.height == 540 ? 480 : 540),
                        "Resizing test window");
                    SDL_SyncWindow(window);
                }
                if (frames >= 6 && adapter->extent2D().width != initialSize.width
                    && adapter->extent2D().height != initialSize.height)
                {
                    viewer->deviceWaitIdle();
                    Log(Debug::Info) << "VSG smoke test passed after " << frames << " presented frames";
                    return;
                }
            }
            if (smokeTest)
                throw std::runtime_error("VSG smoke test interrupted");
        }
    }

    std::unique_ptr<MyGUIPlatform::UiPresenter> createVsgUi(const std::filesystem::path& screenshots)
    {
        return std::make_unique<ClientPresenter>(screenshots);
    }

    int runVsgWindow(const VsgOptions& options)
    {
        Log(Debug::Info) << "VulkanSceneGraph inspection window. Press Escape to exit.";
        try
        {
            auto window = createWindow(options.mSmokeTest, !options.mCell.empty());
            render(window.get(), options);
            return 0;
        }
        catch (const vsg::Exception& error)
        {
            Log(Debug::Error) << "VSG: " << error.message << " (result " << error.result << ")";
        }
        catch (const std::exception& error)
        {
            Log(Debug::Error) << "VSG: " << error.what();
        }
        Log(Debug::Error) << "Check the Vulkan driver and display configuration.";
        return 1;
    }
}
