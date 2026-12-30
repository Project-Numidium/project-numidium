#ifndef NUMIDIUM_COMPONENTS_RENDER_LIGHTING_HPP
#define NUMIDIUM_COMPONENTS_RENDER_LIGHTING_HPP

#include "scene.hpp"

#include <components/misc/strings/lower.hpp>
#include <components/vfs/pathutil.hpp>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Render
{
    // A degenerate segment is a sphere. Longer segments describe a soft beam.
    struct LightVolume
    {
        glm::vec3 mStart{}, mEnd{}, mColor{};
        float mRadius = 0;
        float mDensity = 0;
    };

    // Local presentation modifiers stay separate from the saved user profile.
    struct LightingEnvironment
    {
        float mSunGlare = 1;
        float mLocalScattering = 1;
        float mGroundMist = 1;
        float mRiverMist = 1;
        float mMistHeight = 1;
        float mMistTurbulence = 1;
        float mMistDispersion = 1;
        float mMistSpeed = 1;
        float mMistCoverage = 1;
        float mUnderwaterShafts = 1;
        float mVolumetricFog = 1;
        float mSunShafts = 1;
        float mCloudCoverage = 1;
        float mCloudDensity = 1;
        float mCloudShadows = 1;
        float mTwilight = 0;
        float mTwilightWarmth = 0;
        float mNightDarkness = 0;
        float mMoonlight = 0;
        float mLocalLightBoost = 0;
        float mEmissiveBoost = 1;
        float mBloomThreshold = 1;
        float mSurfaceMoisture = 0;
        float mExposure = 1;
        float mSaturation = 1;
        float mTemperature = 0;
        float mSkyLight = 1;
        float mSunScattering = 1;
        float mHeightFog = 1;
        float mAerialPerspective = 1;
        float mBloom = 1;
        float mWaveStrength = 1;
        float mBounceLight = 1;
    };

    // Directions and emitter offsets are local to a placed fixture.
    struct LightOverride
    {
        glm::vec3 mDirection{}, mOffset{};
        float mInnerCos = 1, mOuterCos = 0, mSpill = 0, mIntensity = 1;
        float mFalloff = 0;
        bool mCastShadows = false;

        bool spot() const { return mDirection != glm::vec3(0); }
    };

    struct LightOverrides
    {
        std::unordered_map<std::string, LightOverride> mModels, mRecords;

        static std::string modelKey(std::string_view path)
        {
            auto key = VFS::Path::normalizeFilename(path);
            if (key.starts_with("meshes/"))
                key.erase(0, 7);
            return key;
        }

        static std::string recordKey(std::string_view id) { return Misc::StringUtils::lowerCase(id); }

        const LightOverride* find(const std::string& model, const std::string& record) const
        {
            if (const auto it = mRecords.find(recordKey(record)); it != mRecords.end())
                return &it->second;
            if (const auto it = mModels.find(modelKey(model)); it != mModels.end())
                return &it->second;
            return nullptr;
        }
    };

    // A zero exposure selects the original display-referred pipeline.
    struct LightingProfile
    {
        float mExposure = 0;
        float mAmbientOcclusion = 0;
        float mContactShadows = 0;
        float mShadowSoftness = 0;
        float mSunScattering = 0;
        float mSkyLight = 0;
        float mFilmic = 0;
        float mContrast = 1;
        float mSaturation = 1;
        float mTemperature = 0;
        float mShadowLift = 0;
        float mBounceLight = 0;
        float mSpecularResponse = 0;
        float mAerialPerspective = 0;
        float mHeightFog = 0;
        float mEmissiveBoost = 0;
        float mBloom = 0;
        float mBloomThreshold = 1;
        float mBloomRadius = 0.5f;
        float mOcclusionRadius = 0;
        int mOcclusionSlices = 3;
        float mContactLength = 0;
        int mReflectionDetail = -1;
        float mWaterAbsorption = 0;
        float mWaveStrength = 1;
        float mReflectionBlur = 0;
        float mEdgeSmoothing = 0;
        float mSharpness = 0;
        float mUnderwater = 0;
        float mPenumbra = 0;
        float mTemporalAA = 0;
        float mEnvironmentBlend = 0;
        float mSunGlare = 0;
        float mLensFlare = 0;
        float mEyeAdaptation = 0;
        float mAirScattering = 0;
        std::shared_ptr<const LightOverrides> mLightOverrides;
        float mInteriorReach = 1;
        float mInteriorFill = 1;
        float mInteriorFloor = 0;
        float mWorldBounce = 0;
        float mBounceScattering = 0;
        int mBounceQuality = 0;
        // Zero keeps the user radius and the inverse-distance lighting model.
        float mLightRadiusScale = 0;
        float mQuadraticAttenuation = 0;
        float mFlickerMovement = 0;
        float mSpotlights = 0;
        int mSpotShadowCount = 0;
        float mLocalScattering = 0;
        float mVolumeShadows = 0;
        float mAnisotropy = 0;
        float mInteriorScattering = 0;
        float mGroundMist = 0;
        float mRiverMist = 0;
        float mMistHeight = 0;
        float mMistTurbulence = 0.5f;
        float mMistDispersion = 0.5f;
        float mMistSpeed = 0.5f;
        float mMistCoverage = 0.5f;
        float mMoonShafts = 0;
        float mUnderwaterShafts = 0;
        float mLightVolumes = 0;
        static constexpr unsigned maxVolumes = 8;
        std::array<LightVolume, maxVolumes> mVolumes{};
        unsigned mVolumeCount = 0;
        float mVolumetricFog = 0;
        float mSunShafts = 0;
        float mCloudShadows = 0;
        float mCloudLighting = 0;
        float mCloudCoverage = 0;
        float mCloudDensity = 0;
        float mCloudAltitude = 12000;
        int mVolumeQuality = 0;
        int mCloudQuality = 0;
        float mWetness = 0;
        float mPuddles = 0;
        float mMaterialResponse = 0;
        float mParallax = 0;
        float mLeafTransmission = 0;
        float mWindResponse = 0;
        float mFoliageLight = 0;
        float mReflections = 0;
        float mReflectionProbe = 0;
        float mIndirectLight = 0;
        float mIrradiance = 0;
        int mTraceQuality = 0;
        float mTwilight = 0;
        float mTwilightWarmth = 0;
        float mNightDarkness = 0;
        float mMoonlight = 0;
        float mLocalLightBoost = 0;
        float mShaftContrast = 0;
        float mCloudRim = 0;
        float mSplitTone = 0;
        float mAdaptationLimit = 1.9f;
        LightingEnvironment mEnvironment;
        std::optional<glm::vec3> mMonochromeTint;

        LightingProfile resolved() const
        {
            LightingProfile result = *this;
            result.mWetness *= mEnvironment.mSurfaceMoisture;
            const float blend = mExposure > 0 ? mEnvironmentBlend : 0.f;
            result.mTwilight *= blend * mEnvironment.mTwilight;
            result.mTwilightWarmth *= blend * mEnvironment.mTwilightWarmth;
            result.mNightDarkness *= blend * mEnvironment.mNightDarkness;
            result.mMoonlight *= blend * mEnvironment.mMoonlight;
            result.mLocalLightBoost *= blend * mEnvironment.mLocalLightBoost;
            if (blend <= 0)
                return result;
            const auto adjust = [&](float value, float scale, float maximum = 1.f) {
                return std::min(maximum, value * std::lerp(1.f, scale, mEnvironmentBlend));
            };
            result.mSunGlare = adjust(mSunGlare, mEnvironment.mSunGlare);
            result.mLocalScattering = adjust(mLocalScattering, mEnvironment.mLocalScattering);
            result.mGroundMist = adjust(mGroundMist, mEnvironment.mGroundMist);
            result.mRiverMist = adjust(mRiverMist, mEnvironment.mRiverMist);
            result.mMistHeight = adjust(mMistHeight, mEnvironment.mMistHeight);
            result.mMistTurbulence = adjust(mMistTurbulence, mEnvironment.mMistTurbulence);
            result.mMistDispersion = adjust(mMistDispersion, mEnvironment.mMistDispersion);
            result.mMistSpeed = adjust(mMistSpeed, mEnvironment.mMistSpeed);
            result.mMistCoverage = adjust(mMistCoverage, mEnvironment.mMistCoverage);
            result.mUnderwaterShafts = adjust(mUnderwaterShafts, mEnvironment.mUnderwaterShafts);
            result.mVolumetricFog = adjust(mVolumetricFog, mEnvironment.mVolumetricFog);
            result.mSunShafts = adjust(mSunShafts, mEnvironment.mSunShafts);
            result.mCloudCoverage = adjust(mCloudCoverage, mEnvironment.mCloudCoverage);
            result.mCloudDensity = adjust(mCloudDensity, mEnvironment.mCloudDensity);
            result.mCloudShadows = adjust(mCloudShadows, mEnvironment.mCloudShadows);
            result.mExposure = adjust(mExposure, mEnvironment.mExposure, 16.f);
            result.mSaturation = adjust(mSaturation, mEnvironment.mSaturation, 2.f);
            result.mTemperature = std::clamp(mTemperature + mEnvironment.mTemperature * mEnvironmentBlend, -1.f, 1.f);
            result.mSkyLight = adjust(mSkyLight, mEnvironment.mSkyLight);
            result.mSunScattering = adjust(mSunScattering, mEnvironment.mSunScattering);
            result.mHeightFog = adjust(mHeightFog, mEnvironment.mHeightFog);
            result.mAerialPerspective = adjust(mAerialPerspective, mEnvironment.mAerialPerspective);
            result.mEmissiveBoost = adjust(mEmissiveBoost, mEnvironment.mEmissiveBoost, 4.f);
            result.mBloomThreshold = adjust(mBloomThreshold, mEnvironment.mBloomThreshold, 4.f);
            result.mBloom = adjust(mBloom, mEnvironment.mBloom);
            result.mWaveStrength = adjust(mWaveStrength, mEnvironment.mWaveStrength, 2.f);
            result.mBounceLight = adjust(mBounceLight, mEnvironment.mBounceLight);
            return result;
        }
    };

    // A simulation clock drives both placed and carried lights. Pausing freezes the phase.
    class LightAnimation
    {
        std::uint32_t mSeed;
        float mPhase;
        float mSpeed;
        bool mFlicker;
        float mTarget = .25f;
        float mBrightness = .675f;
        float mTicks = 0;
        double mLast = -1;

    public:
        LightAnimation(const Light& light, std::uint32_t seed)
            : mSeed(seed)
            , mPhase(static_cast<float>(seed % 997))
            , mSpeed(light.mPulseSlow || light.mFlickerSlow ? .05f
                      : light.mPulse || light.mFlicker      ? .1f
                                                            : 0.f)
            , mFlicker(!light.mPulse && !light.mPulseSlow)
        {
        }

        bool animated() const { return mSpeed != 0; }

        glm::dvec3 displacement(double time, float amplitude) const
        {
            if (!animated() || !mFlicker || amplitude <= 0)
                return {};
            // Continuous phases avoid jumping when a new intensity target is selected.
            const double phase = time * mSpeed * 53. + mPhase;
            return glm::dvec3(std::sin(phase), std::sin(phase * 1.43), std::sin(phase * .81)) * (amplitude * .57);
        }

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
        // Keep the cone attached through frustum culling and priority sorting.
        const LightOverride* mSpot = nullptr;
        glm::vec3 mDirection{};
    };

    // Each cell holds a bit per selected light in priority order. The view
    // grid uses eye-space slopes, so jitter and asymmetric projections do
    // not move a sample relative to its light. Edge cells extend to infinity.
    struct LightGrid
    {
        static constexpr int width = 10, height = 6, slices = 12;
        static constexpr int capacity = 128;
        using Mask = std::array<std::uint32_t, capacity / 32>;
        std::array<Mask, width * height * slices> mCells;

        static int slice(float depth) { return std::clamp(std::ilogb(std::max(depth, 1.f)) - 3, 0, slices - 1); }

        void build(std::span<const ViewLight> lights, float scaleX, float scaleY)
        {
            mCells.fill({});
            for (size_t i = 0; i < std::min<size_t>(capacity, lights.size()); ++i)
            {
                const auto& light = lights[i];
                const float depth = -light.mPosition.z;
                const float radius = light.mRadius * 1.0001f + .001f;
                const int first = slice(depth - radius), last = slice(depth + radius);
                // Sphere/plane tests exclude whole rows and columns. Keep
                // spheres crossing the eye plane, including off-centre ones.
                const auto bounds = [&](float center, float scale, int count) {
                    int lo = 0, hi = count - 1;
                    for (int j = 1; j < count; ++j)
                    {
                        const float slope = 2.f * j / count - 1.f;
                        const float distance = scale * center - depth * slope;
                        const float extent = radius * std::sqrt(scale * scale + slope * slope);
                        if (distance > extent)
                            lo = j;
                        if (distance < -extent)
                        {
                            hi = j - 1;
                            break;
                        }
                    }
                    return std::pair{ lo, hi };
                };
                const auto [left, right] = bounds(light.mPosition.x, scaleX, width);
                const auto [bottom, top] = bounds(light.mPosition.y, scaleY, height);
                for (int z = first; z <= last; ++z)
                    for (int y = bottom; y <= top; ++y)
                        for (int x = left; x <= right; ++x)
                            mCells[(z * height + y) * width + x][i / 32] |= 1u << (i % 32);
            }
        }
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

        void add(const glm::dvec3& eye, float radius, glm::vec3 color, const LightOverride* spot = nullptr,
            glm::vec3 direction = {})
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
            mLights.push_back({ glm::vec3(eye), extent, color / mSettings.mRadiusMultiplier, spot, direction });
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
