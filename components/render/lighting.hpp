#ifndef NUMIDIUM_COMPONENTS_RENDER_LIGHTING_HPP
#define NUMIDIUM_COMPONENTS_RENDER_LIGHTING_HPP

#include "scene.hpp"

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace Render
{
    // A simulation clock drives both placed and carried lights. Pausing freezes the phase.
    class LightAnimation
    {
        std::uint32_t mSeed;
        float mSpeed;
        bool mFlicker;
        float mTarget = .25f;
        float mBrightness = .675f;
        float mTicks = 0;
        double mLast = -1;

    public:
        LightAnimation(const Light& light, std::uint32_t seed)
            : mSeed(seed)
            , mSpeed(light.mPulseSlow || light.mFlickerSlow ? .05f
                      : light.mPulse || light.mFlicker      ? .1f
                                                            : 0.f)
            , mFlicker(!light.mPulse && !light.mPulseSlow)
        {
        }

        bool animated() const { return mSpeed != 0; }

        float sample(double time)
        {
            if (!animated())
                return 1.f;
            if (mLast < 0 || time <= mLast)
            {
                mLast = time;
                return mBrightness;
            }
            const float elapsed = static_cast<float>(time - mLast);
            mLast = time;
            mTicks = std::min(elapsed, .25f) * 15.f * .25f + mTicks * .75f;
            const float step = mSpeed * mTicks;
            mBrightness += std::clamp(mTarget - mBrightness, -step, step);
            if (std::abs(mBrightness - mTarget) < mSpeed)
            {
                mSeed = mSeed * 1664525u + 1013904223u;
                mTarget = mFlicker ? .25f + .75f * static_cast<float>(mSeed >> 8) / 16777216.f
                                   : (mTarget <= .5f ? 1.f : .25f);
            }
            return mBrightness;
        }
    };

    struct ViewLight
    {
        glm::vec3 mPosition;
        float mRadius;
        glm::vec3 mColor;
    };

    struct LightSettings
    {
        float mRadiusMultiplier = 1;
        float mMaximumDistance = 0;
        float mFadeStart = 1;
    };

    // Collect all point sources in eye space before applying the forward shader's capacity.
    class VisibleLights
    {
        std::vector<ViewLight> mLights;
        LightSettings mSettings{};
        double mXScale, mYScale, mXOffset, mYOffset, mFar;
        double mLeft, mRight, mBottom, mTop;

    public:
        void begin(
            LightSettings settings, double xScale, double yScale, double xOffset, double yOffset, double farDistance)
        {
            mLights.clear();
            mSettings = settings;
            mXScale = xScale;
            mYScale = yScale;
            mXOffset = xOffset;
            mYOffset = yOffset;
            mFar = farDistance;
            mLeft = std::hypot(xScale, 1. - xOffset);
            mRight = std::hypot(xScale, 1. + xOffset);
            mBottom = std::hypot(yScale, 1. - yOffset);
            mTop = std::hypot(yScale, 1. + yOffset);
        }

        void add(const glm::dvec3& eye, float radius, glm::vec3 color)
        {
            if (!(radius > 0))
                return;
            const float extent = radius * mSettings.mRadiusMultiplier;
            const double x = mXScale * eye.x + mXOffset * eye.z;
            const double y = mYScale * eye.y + mYOffset * eye.z;
            if (eye.z > extent || -eye.z - extent > mFar || x + eye.z > extent * mRight || -x + eye.z > extent * mLeft
                || y + eye.z > extent * mTop || -y + eye.z > extent * mBottom)
                return;
            const float end = mSettings.mMaximumDistance;
            if (end > 0)
            {
                const auto distance = static_cast<float>(glm::length(eye));
                if (distance >= end)
                    return;
                const float start = end * mSettings.mFadeStart;
                if (distance > start)
                    color *= (end - distance) / (end - start);
            }
            // The shader uses inverse distance in units of radius. Extending the cutoff must
            // not also multiply the intensity near the source.
            mLights.push_back({ glm::vec3(eye), extent, color / mSettings.mRadiusMultiplier });
        }

        std::span<const ViewLight> select(std::size_t capacity, std::size_t budget)
        {
            if (mLights.size() > std::min(capacity, budget))
            {
                // Prefer lights covering a larger angle. Stable ties keep the input order.
                std::stable_sort(mLights.begin(), mLights.end(), [](const ViewLight& a, const ViewLight& b) {
                    return glm::dot(a.mPosition, a.mPosition) * b.mRadius * b.mRadius
                        < glm::dot(b.mPosition, b.mPosition) * a.mRadius * a.mRadius;
                });
            }
            return std::span<const ViewLight>(mLights).first(std::min(capacity, mLights.size()));
        }
    };
}
#endif
