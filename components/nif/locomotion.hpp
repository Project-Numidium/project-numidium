#ifndef NUMIDIUM_COMPONENTS_NIF_LOCOMOTION_HPP
#define NUMIDIUM_COMPONENTS_NIF_LOCOMOTION_HPP

#include "animation.hpp"
#include <components/misc/strings/lower.hpp>

#include <cmath>

namespace Nif
{
    // The simulation supplies world translation and heading. Keep the accumulation
    // bone anchored while preserving the animated pelvis and all descendant tracks.
    struct LocomotionClip
    {
        ActorClip mClip;
        const Channel* mRoot = nullptr;
        float mStride = 0;

        void load(NIFFilePtr file, const std::string& root)
        {
            mClip.load(std::move(file));
            // A mounted clip can contain both rider and mount tracks. Prefer its
            // authored accumulation root even when the default bone also exists.
            auto it = mClip.mTracks.end();
            for (const auto& record : mClip.mFile->mRecords)
            {
                const auto* sequence = dynamic_cast<const NiControllerSequence*>(record.get());
                if (!sequence || !(sequence->mStopTime > sequence->mStartTime))
                    continue;
                it = mClip.mTracks.find(Misc::StringUtils::lowerCase(sequence->mAccumRootName));
                break;
            }
            if (it == mClip.mTracks.end())
                it = mClip.mTracks.find(root);
            mRoot = it == mClip.mTracks.end() ? nullptr : &it->second;
            mStride = 0;
            if (mRoot)
            {
                const auto first = mClip.sample(*mRoot, 0, glm::mat4(1.f));
                const auto last = mClip.sample(*mRoot, std::nextafter(mClip.mDuration, 0.f), glm::mat4(1.f));
                mStride = glm::length(glm::vec2(last[3] - first[3]));
            }
        }

        glm::mat4 sample(const Channel& channel, float time, const glm::mat4& bind) const
        {
            return mClip.sample(channel, &channel == mRoot ? 0.f : time, bind);
        }
    };
}

#endif
