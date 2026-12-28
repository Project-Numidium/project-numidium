#include "screenshotmanager.hpp"
#include <components/sceneutil/frameloop.hpp>

#include <components/sceneutil/frameloop.hpp>

#include <algorithm>
#include <cstring>

namespace MWRender
{
    ScreenshotManager::ScreenshotManager(SceneUtil::FrameLoop* viewer)
        : mViewer(viewer)
    {
    }

    ScreenshotManager::~ScreenshotManager() {}

    void ScreenshotManager::screenshot(osg::Image* image, int w, int h)
    {
        if (auto* presenter = dynamic_cast<SceneCapture*>(mViewer->presenter()))
        {
            if (presenter->captureScene([image = osg::ref_ptr<osg::Image>(image), w, h](const osg::Image& frame) {
                    const double aspect = double(w) / h;
                    const int left = std::max(0, static_cast<int>(frame.s() - frame.t() * aspect) / 2);
                    const int top = std::max(0, static_cast<int>(frame.t() - frame.s() / aspect) / 2);
                    const int columns = frame.s() - 2 * left;
                    const int rows = frame.t() - 2 * top;
                    image->allocateImage(columns, rows, 1, GL_RGB, GL_UNSIGNED_BYTE, 1);
                    for (int y = 0; y < rows; ++y)
                        std::memcpy(image->data(0, rows - 1 - y), frame.data(left, top + y), 3 * columns);
                    image->scaleImage(w, h, 1);
                }))
            {
                mViewer->update();
                mViewer->present();
                mViewer->advance(mViewer->getFrameStamp()->getSimulationTime());
            }
        }
    }
}
