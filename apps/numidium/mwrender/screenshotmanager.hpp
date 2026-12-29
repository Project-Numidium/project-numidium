#ifndef MWRENDER_SCREENSHOTMANAGER_H
#define MWRENDER_SCREENSHOTMANAGER_H

#include <components/sceneutil/frameloop.hpp>
#include <osg/ref_ptr>
#include <filesystem>
#include <vector>

namespace Render
{
    struct HierarchySnapshot;
}

namespace MWRender
{

    class SceneCapture
    {
    public:
        virtual ~SceneCapture() = default;
        virtual void writeHierarchy(const Render::HierarchySnapshot& snapshot, const std::filesystem::path& file) = 0;
        virtual bool captureScene(MyGUIPlatform::UiPresenter::Screenshot callback) = 0;
    };

    class ScreenshotManager
    {
    public:
        ScreenshotManager(SceneUtil::FrameLoop* viewer);
        ~ScreenshotManager();

        std::vector<char> screenshot(int w, int h);

    private:
        osg::ref_ptr<SceneUtil::FrameLoop> mViewer;
    };
}

#endif
