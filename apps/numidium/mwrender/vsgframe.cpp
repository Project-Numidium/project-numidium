#include "vsgframe.hpp"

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
                    vkCmdResetQueryPool(cmd.vk(), mPool, mSlot * 3, 3);
                vkCmdWriteTimestamp(cmd.vk(),
                    start ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, mPool,
                    mSlot * 3 + static_cast<unsigned>(mPoint));
            }
        };
    }

    VsgFrames::VsgFrames(vsg::Window& window, int family)
        : mDevice(window.getDevice())
        , mProfile(std::getenv("NUMIDIUM_VSG_PROFILE") != nullptr)
        , mWorker([this](std::stop_token stop) {
            for (;;)
            {
                mReady.acquire();
                if (stop.stop_requested())
                    return;
                auto transfer = std::move(mTransfer);
                transfer();
            }
        })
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
        info.queryCount = 3 * static_cast<uint32_t>(mSlots.size());
        if (vkCreateQueryPool(mDevice->vk(), &info, nullptr, &mQueries) != VK_SUCCESS)
            Log(Debug::Warning) << "VSG GPU timestamps unavailable";
    }

    VsgFrames::~VsgFrames()
    {
        mWorker.request_stop();
        mReady.release();
        mWorker.join();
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
        uint64_t ticks[3]{};
        if (mQueries
            && vkGetQueryPoolResults(
                   mDevice->vk(), mQueries, slot * 3, 3, sizeof(ticks), ticks, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT)
                == VK_SUCCESS)
        {
            mTotals[GpuPrepare] += ((ticks[1] - ticks[0]) & mTimestampMask) * mPeriod;
            mTotals[Gpu] += ((ticks[2] - ticks[0]) & mTimestampMask) * mPeriod;
            ++mGpuSamples;
        }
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
        mTransfer = std::packaged_task([&task, commands, stamp] {
            auto result = task.transferTask->transferData(vsg::TransferTask::TRANSFER_BEFORE_RECORD_TRAVERSAL);
            if (result.result == VK_SUCCESS)
                for (auto& graph : task.commandGraphs)
                    if (graph->submitOrder < 0)
                        graph->record(commands, stamp, task.databasePager);
            return result;
        });
        auto completion = mTransfer.get_future();
        mReady.release();
        try
        {
            for (auto& graph : task.commandGraphs)
                if (graph->submitOrder >= 0)
                    graph->record(commands, stamp, task.databasePager);
        }
        catch (...)
        {
            completion.wait();
            throw;
        }
        const auto transfer = completion.get();
        if (transfer.result != VK_SUCCESS)
            return transfer.result;
        task.earlyDataTransferredSemaphore = transfer.dataTransferredSemaphore;
        const auto result = task.finish(commands);
        if (result == VK_SUCCESS)
            mSlots[mIndex].mFence = task.fence();
        return result;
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
                         << " gpu=" << (mGpuSamples ? t[Gpu] / mGpuSamples : -1.);
        mTotals.fill(0);
        mSamples = mGpuSamples = 0;
    }
}
