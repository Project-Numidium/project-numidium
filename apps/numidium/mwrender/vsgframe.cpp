#include "vsgframe.hpp"
#include <vsg/core/Exception.h>

#include <components/debug/debuglog.hpp>
#include <vsg/commands/Command.h>
#include <vsg/vk/PhysicalDevice.h>
#include <vsg/vk/Semaphore.h>

#include <cstdlib>
#include <stdexcept>

namespace MWRender
{
    namespace
    {
        constexpr auto queryCount = VsgFrames::timestampCount;

        struct Timestamp final : vsg::Inherit<vsg::Command, Timestamp>
        {
            VkQueryPool mPool;
            const unsigned& mSlot;
            VsgFrames::TimestampPoint mPoint;
            Timestamp(VkQueryPool pool, const unsigned& slot, VsgFrames::TimestampPoint point)
                : mPool(pool)
                , mSlot(slot)
                , mPoint(point)
            {
            }
            void record(vsg::CommandBuffer& cmd) const override
            {
                const bool start = mPoint == VsgFrames::TimestampPoint::Start;
                if (start)
                    vkCmdResetQueryPool(cmd.vk(), mPool, mSlot * queryCount, queryCount);
                vkCmdWriteTimestamp(cmd.vk(),
                    start ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, mPool,
                    mSlot * queryCount + static_cast<unsigned>(mPoint));
            }
        };
    }

    VsgFrames::Recorder::Recorder()
        : mThread([this](std::stop_token stop) {
            for (;;)
            {
                mReady.acquire();
                if (stop.stop_requested())
                    return;
                auto job = std::move(mJob);
                job();
            }
        })
    {
    }

    VsgFrames::Recorder::~Recorder()
    {
        mThread.request_stop();
        mReady.release();
        mThread.join();
    }

    std::future<void> VsgFrames::Recorder::start(std::packaged_task<void()> job)
    {
        auto done = job.get_future();
        mJob = std::move(job);
        mReady.release();
        return done;
    }

    VsgFrames::VsgFrames(vsg::Window& window, int family)
        : mDevice(window.getDevice())
        , mProfile(std::getenv("NUMIDIUM_VSG_PROFILE") != nullptr)
        , mSerialViews(std::getenv("NUMIDIUM_VSG_SERIAL_VIEWS") != nullptr)
    {
        const auto physical = window.getPhysicalDevice();
        const auto bits = physical->getQueueFamilyProperties().at(family).timestampValidBits;
        if (!mProfile || !bits)
            return;
        mPeriod = physical->getProperties().limits.timestampPeriod * 1e-6;
        mTimestampMask = UINT64_MAX >> (64 - bits);
        VkQueryPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = queryCount * static_cast<uint32_t>(mSlots.size());
        if (vkCreateQueryPool(mDevice->vk(), &info, nullptr, &mQueries) != VK_SUCCESS)
            Log(Debug::Warning) << "VSG GPU timestamps unavailable";
    }

    VsgFrames::~VsgFrames()
    {
        if (mQueries)
            vkDestroyQueryPool(mDevice->vk(), mQueries, nullptr);
    }

    void VsgFrames::attach(vsg::CommandGraph& graph, TimestampPoint point)
    {
        if (mQueries)
            graph.addChild(Timestamp::create(mQueries, mIndex, point));
    }

    void VsgFrames::wait(unsigned slot)
    {
        auto& fence = mSlots[slot].mFence;
        if (!fence)
            return;
        if (fence->wait(UINT64_MAX) != VK_SUCCESS)
            throw std::runtime_error("Vulkan frame did not complete");
        fence = {};
        mSlots[slot].mRetired.clear();
        uint64_t ticks[queryCount]{};
        if (mQueries
            && vkGetQueryPoolResults(mDevice->vk(), mQueries, slot * queryCount, queryCount, sizeof(ticks), ticks,
                   sizeof(uint64_t), VK_QUERY_RESULT_64_BIT)
                == VK_SUCCESS)
        {
            // Submission order is upload, shadow workers, reflection, then main.
            // Use adjacent bottom-of-pipe stamps without serializing the queues.
            for (unsigned i = 1; i < queryCount; ++i)
                mTotals[GpuPrepare + i - 1] += ((ticks[i] - ticks[i - 1]) & mTimestampMask) * mPeriod;
            mTotals[Gpu] += ((ticks[queryCount - 1] - ticks[0]) & mTimestampMask) * mPeriod;
            ++mGpuSamples;
        }
    }

    void VsgFrames::retire(std::vector<vsg::ref_ptr<vsg::Node>> resources)
    {
        // begin() has already waited for the current slot. The previous submission
        // is the last possible reader of the detached command and descriptor objects.
        auto& previous = mSlots[(mIndex + mSlots.size() - 1) % mSlots.size()];
        if (previous.mFence)
            previous.mRetired = std::move(resources);
    }

    void VsgFrames::drain()
    {
        for (unsigned i = 0; i < mSlots.size(); ++i)
            wait(i);
    }

    unsigned VsgFrames::begin()
    {
        if (mProfile)
            mLast = Clock::now();
        wait(mIndex);
        mark(Wait);
        return mIndex;
    }

    void VsgFrames::mark(Stage stage)
    {
        if (!mProfile)
            return;
        const auto now = Clock::now();
        mTotals[stage] += std::chrono::duration<double, std::milli>(now - mLast).count();
        mLast = now;
    }

    VkResult VsgFrames::submit(vsg::RecordAndSubmitTask& task, vsg::ref_ptr<vsg::FrameStamp> stamp)
    {
        if (const auto result = task.start(); result != VK_SUCCESS)
            return result;
        // The next transfer must wait at the write stage, before it can
        // overwrite dynamic buffers still referenced by a previous frame.
        task.earlyTransferConsumerCompletedSemaphore->pipelineStageFlags() = VK_PIPELINE_STAGE_TRANSFER_BIT;
        task.lateTransferConsumerCompletedSemaphore->pipelineStageFlags() = VK_PIPELINE_STAGE_TRANSFER_BIT;
        // Only BEFORE_RECORD data is immutable during traversal. VSG handles
        // late data, transfer-consumed semaphores and queue waits in finish().
        auto commands = vsg::RecordedCommandBuffers::create();
        // Each view has its own command pool and traversal. VSG collects the
        // buffers by submitOrder, independent of the order recording finishes.
        vsg::TransferTask::TransferResult transfer;
        std::array<std::future<void>, Main - Upload> jobs;
        try
        {
            jobs[0] = mRecorders[0].start(std::packaged_task([&task, commands, stamp, &transfer] {
                transfer = task.transferTask->transferData(vsg::TransferTask::TRANSFER_BEFORE_RECORD_TRAVERSAL);
                if (transfer.result == VK_SUCCESS)
                    for (auto& graph : task.commandGraphs)
                        if (graph->submitOrder == Upload)
                            graph->record(commands, stamp, task.databasePager);
            }));
            for (auto& graph : task.commandGraphs)
            {
                if (graph->submitOrder == Upload || graph->children.empty())
                    continue;
                if (graph->submitOrder == Main || mSerialViews)
                    graph->record(commands, stamp, task.databasePager);
                else
                {
                    const auto index = graph->submitOrder - Upload;
                    jobs.at(index) = mRecorders.at(index).start(std::packaged_task(
                        [&task, graph, commands, stamp] { graph->record(commands, stamp, task.databasePager); }));
                }
            }
            for (auto& done : jobs)
                if (done.valid())
                    done.get();
        }
        catch (...)
        {
            for (auto& done : jobs)
                if (done.valid())
                    done.wait();
            throw;
        }
        if (transfer.result != VK_SUCCESS)
            return transfer.result;
        task.earlyDataTransferredSemaphore = transfer.dataTransferredSemaphore;
        const auto result = task.finish(commands);
        if (result == VK_SUCCESS)
            mSlots[mIndex].mFence = task.fence();
        return result;
    }

    std::shared_future<void> VsgFrames::enqueue(Packet packet, Result& result)
    {
        return mGraphics
            .start(std::packaged_task([this, packet = std::move(packet), &result] {
                for (const auto& task : packet.mTasks)
                {
                    for (const auto& graph : task->commandGraphs)
                        graph->reset();
                    const auto status = submit(*task, packet.mStamp);
                    if (status != VK_SUCCESS)
                        throw vsg::Exception{ "Vulkan queue submission failed", status };
                }
                mark(Submit);
                result.mRebuild = false;
                for (const auto& presentation : packet.mPresentations)
                {
                    const auto status = presentation->present();
                    if (status == VK_SUBOPTIMAL_KHR || status == VK_ERROR_OUT_OF_DATE_KHR)
                    {
                        result.mRebuild = true;
                        break;
                    }
                    if (status != VK_SUCCESS)
                        throw vsg::Exception{ "Vulkan presentation failed", status };
                }
                mark(Present);
                if (mProfile)
                    result.mPresented = Clock::now();
                finish(packet.mReadback);
            }))
            .share();
    }

    void VsgFrames::finish(bool capture)
    {
        if (capture)
            wait(mIndex);
        mIndex = (mIndex + 1) % mSlots.size();
        if (!mProfile || ++mSamples < 120)
            return;
        const auto& t = mTotals;
        Log(Debug::Info) << "VSG mean ms (" << mSamples << " frames) wait=" << t[Wait] / mSamples
                         << " scene=" << t[Scene] / mSamples << " compile=" << t[Compile] / mSamples
                         << " ui=" << t[Ui] / mSamples << " acquire=" << t[Acquire] / mSamples
                         << " record+submit=" << t[Submit] / mSamples << " present=" << t[Present] / mSamples
                         << " gpuPrepare=" << (mGpuSamples ? t[GpuPrepare] / mGpuSamples : -1.)
                         << " gpuShadows=" << (mGpuSamples ? t[GpuShadows] / mGpuSamples : -1.)
                         << " gpuReflection=" << (mGpuSamples ? t[GpuReflection] / mGpuSamples : -1.)
                         << " gpuMain=" << (mGpuSamples ? t[GpuMain] / mGpuSamples : -1.)
                         << " gpu=" << (mGpuSamples ? t[Gpu] / mGpuSamples : -1.);
        mTotals.fill(0);
        mSamples = mGpuSamples = 0;
    }
}
