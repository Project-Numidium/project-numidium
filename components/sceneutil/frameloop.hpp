#ifndef NUMIDIUM_SCENEUTIL_FRAMELOOP_HPP
#define NUMIDIUM_SCENEUTIL_FRAMELOOP_HPP

#include <osg/Camera>
#include <osg/FrameStamp>
#include <osg/Stats>
#include <osg/Timer>
#include <osgUtil/UpdateVisitor>

#include <components/myguiplatform/uipresenter.hpp>

namespace SceneUtil
{
    // The client owns the clock and the ordering of input, simulation and presentation.
    // The update visitor evaluates the remaining authored callbacks on the CPU only.
    class FrameLoop final : public osg::Referenced
    {
        osg::ref_ptr<osg::Camera> mCamera = new osg::Camera;
        osg::ref_ptr<osg::FrameStamp> mStamp = new osg::FrameStamp;
        osg::ref_ptr<osgUtil::UpdateVisitor> mUpdate = new osgUtil::UpdateVisitor;
        osg::ref_ptr<osg::Stats> mStats = new osg::Stats("Client");
        osg::Timer_t mStart = osg::Timer::instance()->tick();
        osg::ref_ptr<MyGUIPlatform::UiPresenter> mPresenter;
        unsigned mGuiMask, mUiOnlyMask;

    public:
        FrameLoop(MyGUIPlatform::UiPresenter* presenter, unsigned guiMask, unsigned uiOnlyMask)
            : mPresenter(presenter)
            , mGuiMask(guiMask)
            , mUiOnlyMask(uiOnlyMask)
        {
            mCamera->setViewport(0, 0, 1, 1);
            mUpdate->setFrameStamp(mStamp);
        }

        MyGUIPlatform::UiPresenter* presenter() const { return mPresenter.get(); }
        osg::Camera* getCamera() const { return mCamera.get(); }
        osg::FrameStamp* getFrameStamp() const { return mStamp.get(); }
        osg::Stats* getViewerStats() const { return mStats.get(); }
        osg::Timer_t getStartTick() const { return mStart; }
        osg::Node* getSceneData() const { return mCamera->getNumChildren() ? mCamera->getChild(0) : nullptr; }
        osgUtil::UpdateVisitor* getUpdateVisitor() const { return mUpdate.get(); }

        void setSceneData(osg::Node* root)
        {
            mCamera->removeChildren(0, mCamera->getNumChildren());
            if (root)
                mCamera->addChild(root);
        }

        void advance(double simulationTime)
        {
            const auto* timer = osg::Timer::instance();
            const double now = timer->delta_s(mStart, timer->tick());
            const double elapsed = now - mStamp->getReferenceTime();
            const unsigned frame = mStamp->getFrameNumber() + 1;
            mStamp->setFrameNumber(frame);
            mStamp->setReferenceTime(now);
            mStamp->setSimulationTime(simulationTime);
            if (mStats->collectStats("frame_rate") && elapsed > 0)
            {
                mStats->setAttribute(frame, "Reference time", now);
                mStats->setAttribute(frame, "Frame duration", elapsed);
                mStats->setAttribute(frame, "Frame rate", 1.0 / elapsed);
            }
        }

        void update()
        {
            mUpdate->reset();
            mUpdate->setTraversalNumber(mStamp->getFrameNumber());
            mCamera->accept(*mUpdate);
            if (mUpdateUi && (mUpdate->getTraversalMask() & mGuiMask))
                mUpdateUi();
        }

        void present()
        {
            const auto mask = mCamera->getCullMask();
            if (mask & mGuiMask)
                mPresenter->collect();
            mPresenter->present(mStamp, mask == mUiOnlyMask);
        }

        void resize(int width, int height)
        {
            mCamera->setViewport(0, 0, width, height);
        }
        std::function<void()> mUpdateUi;
    };
}
#endif
