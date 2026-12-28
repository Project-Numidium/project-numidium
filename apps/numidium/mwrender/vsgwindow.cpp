#include "vsgwindow.hpp"

#include <components/debug/debuglog.hpp>
#include <components/sdlutil/display.hpp>
#include <components/sdlutil/sdlvideowrapper.hpp>
#include <components/settings/values.hpp>

#include <vsg/app/CommandGraph.h>
#include <vsg/app/RenderGraph.h>
#include <vsg/app/View.h>
#include <vsg/app/Viewer.h>
#include <vsg/app/WindowAdapter.h>
#include <vsg/core/Exception.h>
#include <vsg/vk/PhysicalDevice.h>
#include <vsg/vk/Surface.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <memory>
#include <stdexcept>
#include <string>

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

        NativeWindow createWindow(bool smokeTest)
        {
            const auto& video = Settings::video();
            const int width = smokeTest ? 640 : video.mResolutionX.get();
            const int height = smokeTest ? 480 : video.mResolutionY.get();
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

        vsg::ref_ptr<vsg::WindowAdapter> createSurface(SDL_Window* window)
        {
            Uint32 count = 0;
            const auto* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
            checkSDL(extensions != nullptr, "Querying Vulkan instance extensions");
            const auto traits = vsg::WindowTraits::create();
            const auto extent = pixelSize(window);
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
                    throw vsg::Exception{ "Vulkan queue submission failed", result };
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

        void render(SDL_Window* window, bool smokeTest)
        {
            auto adapter = createSurface(window);
            auto viewer = vsg::Viewer::create();
            viewer->addWindow(adapter);
            auto graph = vsg::CommandGraph::create(adapter, vsg::RenderGraph::create(adapter));
            viewer->assignRecordAndSubmitTaskAndPresentation({ graph });
            if (viewer->presentations.empty() || viewer->recordAndSubmitTasks.empty())
                throw std::runtime_error("VSG did not configure presentation");
            if (const auto result = viewer->compile(); !result)
                throw vsg::Exception{ result.message, result.result };

            const auto initialSize = adapter->extent2D();
            const auto start = SDL_GetTicks();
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
                if (!presentFrame(*viewer))
                {
                    rebuild = true;
                    continue;
                }
                if (!smokeTest)
                    continue;
                ++frames;
                if (frames == 3)
                {
                    checkSDL(SDL_SetWindowSize(window, 800, 540), "Resizing test window");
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

    int runVsgWindow(bool smokeTest)
    {
        Log(Debug::Info) << "Experimental VulkanSceneGraph window. Press Escape to exit. Use OpenGL for gameplay.";
        try
        {
            auto window = createWindow(smokeTest);
            render(window.get(), smokeTest);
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
