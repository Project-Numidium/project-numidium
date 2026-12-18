#ifndef COMPONENTS_LOADINGLISTENER_ASYNCLISTENER_H
#define COMPONENTS_LOADINGLISTENER_ASYNCLISTENER_H

#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "loadinglistener.hpp"

namespace Loading
{
    class AsyncListener : public Listener
    {
    public:
        AsyncListener(Listener& baseListener)
            : mBaseListener(baseListener)
        {
        }

        void setLabel(const std::string& label, bool important) override
        {
            std::lock_guard guard(mMutex);
            mPending.mLabel = label;
            mPending.mImportant = important;
            mPending.mContentFile = false;
        }

        void setContentFile(const std::string& file) override
        {
            std::lock_guard guard(mMutex);
            mPending.mLabel = file;
            mPending.mContentFile = true;
        }

        void setProgressRange(size_t range) override
        {
            std::lock_guard guard(mMutex);
            mPending.mRange = range;
            mPending.mProgress.reset();
            mPending.mIncrease = 0;
        }

        void setProgress(size_t value) override
        {
            std::lock_guard guard(mMutex);
            mPending.mProgress = value;
            mPending.mIncrease = 0;
        }

        void increaseProgress(size_t increase) override
        {
            std::lock_guard guard(mMutex);
            mPending.mIncrease += increase;
        }

        void update()
        {
            // Listener callbacks can render a frame and run CLIENT scripts.
            // Let the worker continue reporting progress while they run.
            Update pending;
            {
                std::lock_guard guard(mMutex);
                std::swap(pending, mPending);
            }
            if (pending.mContentFile)
                mBaseListener.setContentFile(*pending.mLabel);
            else if (pending.mLabel)
                mBaseListener.setLabel(*pending.mLabel, pending.mImportant);
            if (pending.mRange)
                mBaseListener.setProgressRange(*pending.mRange);
            if (pending.mProgress)
                mBaseListener.setProgress(*pending.mProgress);
            if (pending.mIncrease)
                mBaseListener.increaseProgress(pending.mIncrease);
        }

    private:
        struct Update
        {
            std::optional<std::string> mLabel;
            bool mImportant = false;
            bool mContentFile = false;
            std::optional<size_t> mRange;
            std::optional<size_t> mProgress;
            size_t mIncrease = 0;
        };

        Listener& mBaseListener;
        std::mutex mMutex;
        Update mPending;
    };
}

#endif // COMPONENTS_LOADINGLISTENER_ASYNCLISTENER_H
