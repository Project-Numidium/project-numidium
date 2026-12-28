#include "screenshotmanager.hpp"

#include <components/render/image.hpp>

namespace MWRender
{
    ScreenshotManager::ScreenshotManager(SceneUtil::FrameLoop* viewer)
        : mViewer(viewer)
    {
    }

    ScreenshotManager::~ScreenshotManager() = default;

    std::vector<char> ScreenshotManager::screenshot(int w, int h)
    {
        auto* presenter = dynamic_cast<SceneCapture*>(mViewer->presenter());
        if (!presenter)
            return {};

        // A capture may be deferred when the surface is resized. Never retain
        // a reference to the synchronous caller's stack in the pending queue.
        auto result = std::make_shared<Render::ImagePtr>();
        if (!presenter->captureScene([result](Render::ImagePtr image) { *result = std::move(image); }))
            return {};
        mViewer->update();
        mViewer->present();
        mViewer->advance(mViewer->getFrameStamp()->getSimulationTime());
        if (!*result)
            return {};
        return Render::encodeImage(Render::cropAndScale(**result, w, h), "jpg");
    }
}
