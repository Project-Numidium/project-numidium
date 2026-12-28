#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_SCREENCAPTURE_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_SCREENCAPTURE_H

#include <components/misc/guarded.hpp>
#include <components/render/image.hpp>

#include <functional>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace SceneUtil
{
    class WorkQueue;
    class WorkItem;

    std::filesystem::path writeScreenshotToFile(
        const std::filesystem::path& screenshotPath, const std::string& screenshotFormat, const Render::Image& image);

    class WriteScreenshotToFileOperation
    {
    public:
        WriteScreenshotToFileOperation(const std::filesystem::path& screenshotPath, const std::string& screenshotFormat,
            std::function<void(std::string)> callback);

        void operator()(const Render::Image& image);

    private:
        const std::filesystem::path mScreenshotPath;
        const std::string mScreenshotFormat;
        const std::function<void(std::string)> mCallback;
    };

    class AsyncScreenCaptureOperation
    {
    public:
        AsyncScreenCaptureOperation(
            std::shared_ptr<SceneUtil::WorkQueue> queue, std::shared_ptr<WriteScreenshotToFileOperation> impl);

        ~AsyncScreenCaptureOperation();

        void stop();

        void operator()(Render::ImagePtr image);

    private:
        const std::shared_ptr<SceneUtil::WorkQueue> mQueue;
        const std::shared_ptr<WriteScreenshotToFileOperation> mImpl;
        Misc::ScopeGuarded<std::vector<std::shared_ptr<SceneUtil::WorkItem>>> mWorkItems;
    };
}

#endif
