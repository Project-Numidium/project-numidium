#ifndef NUMIDIUM_SCENEUTIL_FRAMELOOP_HPP
#define NUMIDIUM_SCENEUTIL_FRAMELOOP_HPP

#include <algorithm>
#include <functional>
#include <memory>

#include <components/misc/framehistory.hpp>
#include <components/myguiplatform/uipresenter.hpp>

namespace SceneUtil
{
    // The client owns the clock and the ordering of input, simulation and presentation.
    // Simulation owners publish poses before presentation. Only the UI needs a frame hook.
    class FrameLoop final
    {
        Render::FrameTime mTime{};
        int mWidth = 1;
        int mHeight = 1;
        unsigned mCullMask = ~0u;
        unsigned mUpdateMask = ~0u;
        std::shared_ptr<Misc::FrameHistory> mStats = std::make_shared<Misc::FrameHistory>();
        const Misc::FrameClock::time_point mStart = Misc::FrameClock::now();
        MyGUIPlatform::UiPresenter& mPresenter;
        unsigned mGuiMask, mUiOnlyMask;

    public:
        FrameLoop(MyGUIPlatform::UiPresenter& presenter, unsigned guiMask, unsigned uiOnlyMask)
            : mPresenter(presenter)
            , mGuiMask(guiMask)
            , mUiOnlyMask(uiOnlyMask)
        {
        }

        MyGUIPlatform::UiPresenter* presenter() const { return &mPresenter; }
        int width() const { return mWidth; }
        int height() const { return mHeight; }
        unsigned getCullMask() const { return mCullMask; }
        void setCullMask(unsigned mask) { mCullMask = mask; }
        const Render::FrameTime& time() const { return mTime; }
        const std::shared_ptr<Misc::FrameHistory>& getViewerStats() const { return mStats; }
        Misc::FrameClock::time_point getStartTick() const { return mStart; }
        unsigned getUpdateMask() const { return mUpdateMask; }
        void setUpdateMask(unsigned mask) { mUpdateMask = mask; }

        // Loading and UI frames advance real time without advancing the simulation.
        void advance() { advance(mTime.mSimulation); }

        void advance(double simulationTime)
        {
            const double now = Misc::secondsBetween(mStart, Misc::FrameClock::now());
            const double elapsed = now - mTime.mReference;
            const unsigned frame = mTime.mFrame + 1;
            mTime = { frame, now, simulationTime, true };
            if (mStats->collectStats("frame_rate") && elapsed > 0)
            {
                mStats->setAttribute(frame, "Reference time", now);
                mStats->setAttribute(frame, "Frame duration", elapsed);
                mStats->setAttribute(frame, "Frame rate", 1.0 / elapsed);
            }
        }

        void update()
        {
            if (mUpdateUi && (mUpdateMask & mGuiMask))
                mUpdateUi();
        }

        void present()
        {
            if (mCullMask & mGuiMask)
                mPresenter.collect();
            mPresenter.present(mTime, mCullMask == mUiOnlyMask);
        }

        void resize(int width, int height)
        {
            mWidth = std::max(1, width);
            mHeight = std::max(1, height);
        }
        std::function<void()> mUpdateUi;
    };
}
#endif
