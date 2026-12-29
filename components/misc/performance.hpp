#ifndef NUMIDIUM_MISC_PERFORMANCE_HPP
#define NUMIDIUM_MISC_PERFORMANCE_HPP

#include "framestats.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace Misc
{
    // Only the client thread publishes completed samples. Never expose the renderer's
    // in-flight counters or a worker-owned resource to a script.
    struct Performance
    {
        struct RenderTimes
        {
            double mWait = 0, mScene = 0, mCompile = 0, mUi = 0, mAcquire = 0, mSubmit = 0, mPresent = 0;
            struct Gpu
            {
                double mTotal, mPrepare, mShadows, mReflection, mMain;
            };
            std::optional<Gpu> mGpu;
        };
        struct Geometry
        {
            unsigned mPlacements = 0, mRuns = 0, mGroups = 0, mRegions = 0;
            unsigned mOpaque = 0, mVisible = 0, mTriangles = 0, mDraws = 0;
            bool mReady = false;
        };
        struct Resources final : FrameStats
        {
            std::map<std::string, double> mValues;
            bool collectStats(const std::string&) const override { return true; }
            void setAttribute(unsigned, const std::string& name, double value) override { mValues[name] = value; }
        };
        std::function<void(Resources&)> mReadResources;
        std::string mDevice;
        unsigned mWidth = 0, mHeight = 0;
        bool mFrames = false, mDetailed = false, mResources = false;
        RenderTimes mRender;
        Geometry mPages, mModels;
        unsigned mCascadeHits = 0, mCascadeCount = 0;
        double mReflectionCoverage = 0;
        unsigned mTerrain = 0, mTextures = 0;
        std::array<double, 120> mIntervals{};
        size_t mNext = 0, mCount = 0;
        FrameClock::time_point mLast{};
        void monitor(bool frames, bool detailed, bool resources)
        {
            if (!frames || !mFrames)
            {
                mNext = mCount = 0;
                mLast = {};
            }
            if (!detailed)
                mRender = {};
            mFrames = frames;
            mDetailed = detailed;
            mResources = resources;
        }
        void presented(FrameClock::time_point now)
        {
            if (!mFrames || now == FrameClock::time_point{})
                return;
            if (mLast != FrameClock::time_point{} && now > mLast)
            {
                mIntervals[mNext] = secondsBetween(mLast, now) * 1000;
                mNext = (mNext + 1) % mIntervals.size();
                mCount = std::min(mCount + 1, mIntervals.size());
            }
            mLast = now;
        }

        // Private sessions run on the client thread. Keep their costs separate
        // from remote server work, which this client cannot measure.
        struct Cpu
        {
            std::optional<double> mSimulation, mPhysics, mMovement, mScripts;
        };
        Cpu mCpu;
        inline static thread_local Cpu* sCurrent = nullptr;
        struct Frame
        {
            Cpu mSample;
            Performance& mOwner;
            Cpu* mPrevious;
            explicit Frame(Performance& performance)
                : mOwner(performance)
                , mPrevious(std::exchange(sCurrent, performance.mDetailed ? &mSample : nullptr))
            {
            }
            ~Frame()
            {
                mOwner.mCpu = mSample;
                sCurrent = mPrevious;
            }
        };
        struct Timer
        {
            std::optional<double>* mCounter = nullptr;
            FrameClock::time_point mStart;
            explicit Timer(std::optional<double> Cpu::*field)
            {
                if (sCurrent)
                {
                    mCounter = &(sCurrent->*field);
                    mStart = FrameClock::now();
                }
            }
            ~Timer()
            {
                if (mCounter)
                    *mCounter = mCounter->value_or(0.) + secondsBetween(mStart, FrameClock::now()) * 1000;
            }
        };
    };
}
#endif
