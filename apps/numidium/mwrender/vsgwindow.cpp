#include "vsgwindow.hpp"

#include "screenshotmanager.hpp"
#include "vsgpreviews.hpp"
#include "vsgscene.hpp"
#include "vsgui.hpp"

#include <components/debug/debuglog.hpp>
#include <components/sdlutil/display.hpp>
#include <components/sdlutil/sdlvideowrapper.hpp>
#include <components/settings/values.hpp>

#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>
#include <vsg/app/View.h>
#include <vsg/app/Viewer.h>
#include <vsg/app/WindowAdapter.h>
#include <vsg/commands/Command.h>
#include <vsg/core/Exception.h>
#include <vsg/state/Buffer.h>
#include <vsg/vk/CommandBuffer.h>
#include <vsg/vk/DeviceFeatures.h>
#include <vsg/vk/Fence.h>
#include <vsg/vk/PhysicalDevice.h>
#include <vsg/vk/Surface.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstdlib>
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
            const SDLUtil::VSyncMode sync = Settings::video().mVsyncMode;
            if (sync == SDLUtil::VSyncMode::Disabled)
                traits->swapchainPreferences.presentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
            else if (sync == SDLUtil::VSyncMode::Adaptive)
                traits->swapchainPreferences.presentMode = VK_PRESENT_MODE_FIFO_RELAXED_KHR;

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
        bool presentFrame(vsg::Viewer& viewer)
        {
            if (!viewer.advanceToNextFrame())
                throw std::runtime_error("VSG could not acquire the next swapchain image");
            viewer.handleEvents();
            viewer.update();
            for (auto& task : viewer.recordAndSubmitTasks)
            {
                for (auto& graph : task->commandGraphs)
                    graph->reset();
                if (const VkResult result = task->submit(vsg::ref_ptr<vsg::FrameStamp>(viewer.getFrameStamp()));
                    result != VK_SUCCESS)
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
                osg::ref_ptr<osg::Image> image;
                if (screenshot)
                {
                    image = new osg::Image;
                    image->allocateImage(mSize.width, mSize.height, 1, GL_RGB, GL_UNSIGNED_BYTE, 1);
                    image->setOrigin(osg::Image::TOP_LEFT);
                }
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
                            SDL_PIXELFORMAT_RGB24, image->data(), 3 * mSize.width);
                memory->unmap();
                mBuffer = {};
                checkSDL(saved, "Saving Vulkan frame");
                if (image)
                    screenshot(*image);
            }
        };

        class ClientPresenter final : public MyGUIPlatform::UiPresenter, public InteriorPresenter, public SceneCapture
        {
            SDL_Window* mWindow = nullptr;
            vsg::ref_ptr<vsg::WindowAdapter> mAdapter;
            vsg::ref_ptr<vsg::Viewer> mViewer;
            vsg::ref_ptr<vsg::CommandGraph> mGraph;
            VsgPreviews mPreviews;
            std::shared_ptr<UiPass> mPass;
            std::weak_ptr<VsgScene> mActive;
            vsg::ref_ptr<vsg::Group> mDisplayed;

            void configure(VsgScene* scene)
            {
                // A fresh task set drops dynamic transfers and shader state from the previous cell.
                if (mViewer)
                    mViewer->deviceWaitIdle();
                mViewer = vsg::Viewer::create();
                mViewer->addWindow(mAdapter);
                mGraph = vsg::CommandGraph::create(mAdapter);
                mPass = addUiPass(*mAdapter, *mGraph, scene, mPreviews);
                mViewer->assignRecordAndSubmitTaskAndPresentation({ mGraph });
                if (mViewer->presentations.empty() || mViewer->recordAndSubmitTasks.empty())
                    throw std::runtime_error("VSG did not configure client presentation");
                if (const auto result = mViewer->compile(); !result)
                    throw std::runtime_error(result.message);
                if (mDisplayed.get() != (scene ? scene->root().get() : nullptr))
                    Log(Debug::Verbose) << "VSG client scene: " << (scene ? "live interior" : "legacy background");
                mDisplayed = scene ? scene->root() : vsg::ref_ptr<vsg::Group>{};
            }
            std::vector<MyGUIPlatform::Batch> mBatches;
            bool mRebuild = false;
            Screenshot mScreenshot;
            Screenshot mSceneCapture;
            std::filesystem::path mScreenshots;
            std::set<unsigned> mTestFrames;
            unsigned mFrame = 0;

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
                if (mViewer)
                    mViewer->deviceWaitIdle();
            }

            std::shared_ptr<InteriorLayer> prepareInterior(Resource::ResourceSystem& resources,
                const EsmLoader::CellContent& cell, const EsmLoader::Interior& interior,
                std::string_view suffix) override
            {
                return std::make_shared<VsgScene>(
                    resources, cell, interior, suffix, mAdapter->extent2D(), mAdapter->surfaceFormat().format);
            }

            void showInterior(const std::shared_ptr<InteriorLayer>& layer) override
            {
                mActive = std::dynamic_pointer_cast<VsgScene>(layer);
            }

            bool captureScene(Screenshot callback) override
            {
                if (mActive.expired() || (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MINIMIZED))
                    return false;
                mSceneCapture = std::move(callback);
                return true;
            }

            void capture(Screenshot callback) override { mScreenshot = std::move(callback); }

            void initialize(SDL_Window* window) override
            try
            {
                mWindow = window;
                mAdapter = createSurface(window, true, true, true);
                configure(nullptr);
                Log(Debug::Info) << "VSG client UI ready with offscreen OpenGL scene and preview targets";
            }
            catch (const vsg::Exception& error)
            {
                throw std::runtime_error("VSG UI initialization: " + error.message);
            }

            void draw(osg::State&, std::span<const MyGUIPlatform::Batch> batches) override
            {
                mBatches.insert(mBatches.end(), batches.begin(), batches.end());
            }

            void swapBuffersImplementation(osg::GraphicsContext* gc) override
            try
            {
                const auto size = pixelSize(mWindow);
                if (!size.width || !size.height || (SDL_GetWindowFlags(mWindow) & SDL_WINDOW_MINIMIZED))
                {
                    mBatches.clear();
                    return;
                }
                if (mRebuild || size.width != mAdapter->extent2D().width || size.height != mAdapter->extent2D().height)
                {
                    mAdapter->updateExtents(size.width, size.height);
                    mAdapter->resize();
                    mRebuild = false;
                    Log(Debug::Verbose) << "VSG UI resize: " << size.width << "x" << size.height;
                }
                const auto scene = mActive.lock();
                const auto* stamp = gc->getState()->getFrameStamp();
                const bool partsChanged = scene && scene->updateActors(stamp ? stamp->getFrameNumber() : mFrame);
                const bool previewsChanged
                    = mPreviews.update(*mAdapter, mBatches, stamp ? stamp->getFrameNumber() : mFrame);
                if (partsChanged || previewsChanged || mDisplayed.get() != (scene ? scene->root().get() : nullptr))
                    configure(scene.get());
                if (mSceneCapture)
                    mBatches.clear();
                mPass->prepare(*gc->getState(), mBatches, mAdapter->extent2D(), scene.get());
                mBatches.clear();
                vsg::ref_ptr<Capture> capture;
                const bool test = mTestFrames.contains(++mFrame);
                if (test || mScreenshot || mSceneCapture)
                {
                    capture = Capture::create(mAdapter);
                    mGraph->addChild(capture);
                }
                mRebuild = !presentFrame(*mViewer);
                // One staging arena shared by the dynamic vertex and texture uploads.
                // Finish this submission before replacing or retiring any of its resources.
                auto fence = mViewer->recordAndSubmitTasks.front()->fence();
                if (!fence || fence->wait(UINT64_MAX) != VK_SUCCESS)
                    throw std::runtime_error("Vulkan UI submission did not complete");
                if (capture)
                {
                    mGraph->children.pop_back();
                    const auto path
                        = test ? mScreenshots / ("vsg-ui-" + std::to_string(mFrame) + ".bmp") : std::filesystem::path{};
                    auto preview = std::exchange(mSceneCapture, {});
                    capture->save(path, preview ? preview : std::exchange(mScreenshot, {}));
                    if (test)
                        Log(Debug::Verbose) << "VSG captured UI frame " << mFrame;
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
                view = vsg::View::create(scene->camera(), scene->root());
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

    osg::ref_ptr<MyGUIPlatform::UiPresenter> createVsgUi(const std::filesystem::path& screenshots)
    {
        return new ClientPresenter(screenshots);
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
        Log(Debug::Error) << "Check your Vulkan driver or start with --renderer=opengl.";
        return 1;
    }
}
