#ifndef NUMIDIUM_MWRENDER_VSGFRAME_HPP
#define NUMIDIUM_MWRENDER_VSGFRAME_HPP

#include "nfx.hpp"

#include <components/misc/performance.hpp>
#include <vsg/app/Viewer.h>
#include <vsg/vk/Fence.h>

#include <array>
#include <chrono>
#include <future>
#include <semaphore>
#include <thread>

namespace MWRender
{
    // The client owns one graphics submission per frame. Slots are independent
    // of the swapchain image index (acquire may return images in any order).
    class VsgFrames
    {
        using Clock = std::chrono::steady_clock;
        struct Slot
        {
            vsg::ref_ptr<vsg::Fence> mFence;
            bool mTimed = false;
            std::vector<vsg::ref_ptr<vsg::Node>> mRetired;
        };
        vsg::ref_ptr<vsg::Device> mDevice;
        std::array<Slot, 2> mSlots;
        unsigned mIndex = 0;
        bool mProfile;
        bool mMeasure = false;
        bool mTimeEffects = false;
        bool mTrackPresent = false;
        std::array<double, 7> mCpu{};
        std::optional<Misc::Performance::RenderTimes::Gpu> mGpu;
        VkQueryPool mQueries = VK_NULL_HANDLE;
        uint64_t mTimestampMask = 0;
        double mPeriod = 0;
        Clock::time_point mLast;
        std::array<double, 12> mTotals{};
        unsigned mSamples = 0;
        unsigned mGpuSamples = 0;

        struct Recorder
        {
            std::packaged_task<void()> mJob;
            std::binary_semaphore mReady{ 0 };
            std::jthread mThread;

            Recorder();
            ~Recorder();
            std::future<void> start(std::packaged_task<void()> job);
        };
        // Bound the worker count independently of the number of depth layers.
        static constexpr int shadowWorkers = 3;
        std::array<Recorder, 2 + shadowWorkers> mRecorders;
        bool mSerialViews;
        Recorder mGraphics;

        void wait(unsigned slot);

    public:
        enum Order
        {
            Upload = -2 - shadowWorkers,
            Shadow = Upload + 1,
            Reflection = -1,
            Main = 0
        };
        enum Stage
        {
            Wait,
            Scene,
            Compile,
            Ui,
            Acquire,
            Submit,
            Present,
            Gpu,
            GpuPrepare,
            GpuShadows,
            GpuReflection,
            GpuMain
        };
        VsgFrames(vsg::Window& window, int family);
        ~VsgFrames();
        void retire(std::vector<vsg::ref_ptr<vsg::Node>> resources);
        void drain();
        unsigned begin(bool trackPresent, bool detailed, EffectMetrics& metrics);
        void publish(Misc::Performance& performance) const;
        void mark(Stage stage);
        enum class TimestampPoint : unsigned
        {
            Start,
            Prepared,
            Shadows,
            Reflection,
            Rendered,
            Count
        };
        static constexpr unsigned timestampCount = static_cast<unsigned>(TimestampPoint::Count);
        void attach(vsg::CommandGraph& graph, TimestampPoint point);
        void stampEffect(vsg::Group& graph, unsigned index, bool end);
        VkResult submit(vsg::RecordAndSubmitTask& task, vsg::ref_ptr<vsg::FrameStamp> stamp);
        void finish(bool capture);

        // At most one packet is recorded while the game starts its next simulation step.
        // Acquiring the image and collecting input remain on the SDL thread.
        struct Packet
        {
            vsg::ref_ptr<vsg::FrameStamp> mStamp;
            vsg::RecordAndSubmitTasks mTasks;
            vsg::Viewer::Presentations mPresentations;
            bool mReadback;
        };
        struct Result
        {
            bool mRebuild = false;
            Clock::time_point mPresented{};
        };
        std::shared_future<void> enqueue(Packet packet, Result& result);
    };
}
#endif
