#ifndef MWRENDER_SCREENSHOTMANAGER_H
#define MWRENDER_SCREENSHOTMANAGER_H

#include <components/sceneutil/frameloop.hpp>
#include <functional>
#include <osg/ref_ptr>


namespace MWRender
{

    class SceneCapture
    {
    public:
        virtual ~SceneCapture() = default;
        virtual bool captureScene(std::function<void(const osg::Image&)> callback) = 0;
    };

    class ScreenshotManager
    {
    public:
        ScreenshotManager(SceneUtil::FrameLoop* viewer);
        ~ScreenshotManager();

        void screenshot(osg::Image* image, int w, int h);

    private:
        osg::ref_ptr<SceneUtil::FrameLoop> mViewer;
    };
}

#endif
