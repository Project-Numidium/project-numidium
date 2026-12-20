#include "weather.hpp"

#include <components/esm/stringrefid.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>

#include <components/misc/rng.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"

#include "../mwmechanics/actorutil.hpp"

#include "../mwsound/sound.hpp"

#include "../mwrender/renderingmanager.hpp"
#include "../mwrender/sky.hpp"

#include "cellstore.hpp"
#include "esmstore.hpp"
#include "player.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace MWWorld
{
    namespace
    {
        // linear interpolate between x and y based on factor.
        float lerp(float x, float y, float factor)
        {
            return x * (1 - factor) + y * factor;
        }
        // linear interpolate between x and y based on factor.
        osg::Vec4f lerp(const osg::Vec4f& x, const osg::Vec4f& y, float factor)
        {
            return x * (1 - factor) + y * factor;
        }

        // Sign-safe and finite-safe division.
        float safeDivide(float numerator, float divisor)
        {
            if (divisor != 0.0f)
                return numerator / divisor;

            float magnitude = numerator != 0.0f ? std::numeric_limits<float>::max() : 0.0f;
            return std::signbit(numerator) != std::signbit(divisor) ? -magnitude : magnitude;
        }
    }

    template <typename T>
    T TimeOfDayInterpolator<T>::getValue(
        const float gameHour, const TimeOfDaySettings& timeSettings, const std::string& prefix) const
    {
        WeatherSetting setting = timeSettings.getSetting(prefix);
        float preSunriseTime = setting.mPreSunriseTime;
        float postSunriseTime = setting.mPostSunriseTime;
        float preSunsetTime = setting.mPreSunsetTime;
        float postSunsetTime = setting.mPostSunsetTime;

        // night
        if (gameHour < timeSettings.mNightEnd - preSunriseTime || gameHour > timeSettings.mNightStart + postSunsetTime)
            return mNightValue;
        // sunrise
        else if (gameHour >= timeSettings.mNightEnd - preSunriseTime
            && gameHour <= timeSettings.mDayStart + postSunriseTime)
        {
            float duration = timeSettings.mDayStart + postSunriseTime - timeSettings.mNightEnd + preSunriseTime;
            float middle = timeSettings.mNightEnd - preSunriseTime + duration / 2.f;

            if (gameHour <= middle)
            {
                // fade in
                float advance = middle - gameHour;
                float factor = 0.f;
                if (duration > 0)
                    factor = advance / duration * 2;
                return lerp(mSunriseValue, mNightValue, factor);
            }
            else
            {
                // fade out
                float advance = gameHour - middle;
                float factor = 1.f;
                if (duration > 0)
                    factor = advance / duration * 2;
                return lerp(mSunriseValue, mDayValue, factor);
            }
        }
        // day
        else if (gameHour > timeSettings.mDayStart + postSunriseTime && gameHour < timeSettings.mDayEnd - preSunsetTime)
            return mDayValue;
        // sunset
        else if (gameHour >= timeSettings.mDayEnd - preSunsetTime
            && gameHour <= timeSettings.mNightStart + postSunsetTime)
        {
            float duration = timeSettings.mNightStart + postSunsetTime - timeSettings.mDayEnd + preSunsetTime;
            float middle = timeSettings.mDayEnd - preSunsetTime + duration / 2.f;

            if (gameHour <= middle)
            {
                // fade in
                float advance = middle - gameHour;
                float factor = 0.f;
                if (duration > 0)
                    factor = advance / duration * 2;
                return lerp(mSunsetValue, mDayValue, factor);
            }
            else
            {
                // fade out
                float advance = gameHour - middle;
                float factor = 1.f;
                if (duration > 0)
                    factor = advance / duration * 2;
                return lerp(mSunsetValue, mNightValue, factor);
            }
        }
        // shut up compiler
        return T();
    }

    template class MWWorld::TimeOfDayInterpolator<float>;
    template class MWWorld::TimeOfDayInterpolator<osg::Vec4f>;

    osg::Vec3f Weather::defaultDirection()
    {
        static const osg::Vec3f direction = osg::Vec3f(0.f, 1.f, 0.f);
        return direction;
    }

    void Weather::blank()
    {
        mName.clear();
        mCloudTexture.clear();
        mParticleEffect.clear();
        mRainEffect.clear();
        mAmbientLoopSoundID = {};
        mRainLoopSoundID = {};
        mThunderSoundID.fill({});
        mSkyColor.blank();
        mFogColor.blank();
        mAmbientColor.blank();
        mSunColor.blank();
        mLandFogDepth.blank();
        mSunDiscSunsetColor = {};
        mStormDirection = defaultDirection();
        mStormParticleRotation = defaultDirection();
        mScriptId = {};
        mWindSpeed = {};
        mCloudSpeed = {};
        mGlareView = {};
        mDL.FogFactor = {};
        mDL.FogOffset = {};
        mRainSpeed = {};
        mRainEntranceSpeed = 1.f;
        mRainMaxRaindrops = {};
        mRainDiameter = {};
        mRainThreshold = {};
        mRainMinHeight = {};
        mRainMaxHeight = {};
        mCloudsMaximumPercent = 1.f;
        mTransitionDelta = {};
        mThunderFrequency = {};
        mThunderThreshold = {};
        mFlashDecrement = {};
        mIsStorm = {};
        mRipplesEnabled = {};
        mUseTorches = true;
        mOcclusionEnabled = {};
    }

    MoonModel::MoonModel(float fadeInStart, float fadeInFinish, float fadeOutStart, float fadeOutFinish,
        float axisOffset, float speed, float dailyIncrement, float fadeStartAngle, float fadeEndAngle,
        float moonShadowEarlyFadeAngle, float sunriseHour, float sunsetHour)
        : mFadeInStart(fadeInStart)
        , mFadeInFinish(fadeInFinish)
        , mFadeOutStart(fadeOutStart)
        , mFadeOutFinish(fadeOutFinish)
        , mAxisOffset(axisOffset)
        , mSpeed(speed)
        , mDailyIncrement(dailyIncrement)
        , mFadeStartAngle(fadeStartAngle)
        , mFadeEndAngle(fadeEndAngle)
        , mMoonShadowEarlyFadeAngle(moonShadowEarlyFadeAngle)
        , mSunriseHour(sunriseHour)
        , mSunsetHour(sunsetHour)
    {
        calculateSettings();
        buildCycle();
    }

    MoonModel::MoonModel(const std::string& name)
        : mFadeInStart(Fallback::Map::getFloat("Moons_" + name + "_Fade_In_Start"))
        , mFadeInFinish(Fallback::Map::getFloat("Moons_" + name + "_Fade_In_Finish"))
        , mFadeOutStart(Fallback::Map::getFloat("Moons_" + name + "_Fade_Out_Start"))
        , mFadeOutFinish(Fallback::Map::getFloat("Moons_" + name + "_Fade_Out_Finish"))
        , mAxisOffset(Fallback::Map::getFloat("Moons_" + name + "_Axis_Offset"))
        , mSpeed(Fallback::Map::getFloat("Moons_" + name + "_Speed"))
        , mDailyIncrement(Fallback::Map::getFloat("Moons_" + name + "_Daily_Increment"))
        , mFadeStartAngle(Fallback::Map::getFloat("Moons_" + name + "_Fade_Start_Angle"))
        , mFadeEndAngle(Fallback::Map::getFloat("Moons_" + name + "_Fade_End_Angle"))
        , mMoonShadowEarlyFadeAngle(Fallback::Map::getFloat("Moons_" + name + "_Moon_Shadow_Early_Fade_Angle"))
        , mSunriseHour(Fallback::Map::getFloat("Weather_Sunrise_Time"))
        , mSunsetHour(Fallback::Map::getFloat("Weather_Sunset_Time"))
    {
        calculateSettings();
        buildCycle();
    }

    void MoonModel::calculateSettings()
    {
        // Morrowind's moon speed is tied to day length. A shorter day means a faster sun and
        // (weirdly) a faster moon too. The reverse-engineered formula is
        // mSpeed * 180 degrees (a full hemisphere) / day length (vanilla is 12 hours).
        float dayLength = mSunsetHour - mSunriseHour;
        mDegreesPerHour = safeDivide(mSpeed * 180.0f, dayLength);

        // Morrowind appears to have a minimum speed to avoid situations where the moon can't
        // complete a full rotation in a single 24-hour period. The minimum is 1 rotation in 23 hours.
        // Also weirdly, the minimum only applies to moon speeds that aren't literally signed negative.
        if (!std::signbit(mDegreesPerHour))
            mDegreesPerHour = std::max(mDegreesPerHour, 180.0f / 23.0f);

        // Morrowind appears to reduce mDailyIncrement with mod 24.0f to avoid situations where
        // the moon would increment more than an entire rotation in a single day.
        mDailyIncrement = std::fmod(mDailyIncrement, 24.0f);
    }

    void MoonModel::buildCycle()
    {
        // The moon changes to the next day's rise hour when it's out of sight, so each day depends
        // on the previous. We calculate an extra cycle to make the cached cycle accurate.
        constexpr int firstDay = 1 - sDaysPerCycle;
        float currentRiseHour = riseHour(firstDay);

        for (int day = firstDay + 1; day <= sDaysPerCycle; ++day)
        {
            float nextRiseHour = riseHour(day);
            float handover = handoverHour(currentRiseHour, nextRiseHour);

            if (day >= 1)
                mCycle[dayOfCycle(day)] = { currentRiseHour, handover };

            if (handover < 24.0f)
                currentRiseHour = nextRiseHour;
        }
    }

    MWRender::MoonState MoonModel::calculateState(const TimeStamp& gameTime) const
    {
        const CycleDay& today = mCycle[dayOfCycle(gameTime.getDay())];
        bool postHandover = gameTime.getHour() >= today.mHandoverHour;
        float currentRiseHour = postHandover ? mCycle[dayOfCycle(gameTime.getDay() + 1)].mRiseHour : today.mRiseHour;
        float rotationFromHorizon = angle(gameTime.getHour(), currentRiseHour);

        return { rotationFromHorizon,
            mAxisOffset, // Reverse engineered from Morrowind's scene graph rotation matrices.
            phase(gameTime.getDay(), postHandover), shadowBlend(rotationFromHorizon),
            earlyMoonShadowAlpha(rotationFromHorizon) * hourlyAlpha(gameTime.getHour()) };
    }

    inline float MoonModel::hoursUntilVisible() const
    {
        return safeDivide(mFadeEndAngle - mMoonShadowEarlyFadeAngle, rotation(1.0f));
    }

    inline float MoonModel::hoursUntilInvisible() const
    {
        return safeDivide(180.0f - mFadeEndAngle + mMoonShadowEarlyFadeAngle, rotation(1.0f));
    }

    inline float MoonModel::hourOfDay(float hours)
    {
        float hour = std::fmod(hours, 24.0f);
        return hour < 0.0f ? hour + 24.0f : hour;
    }

    inline int MoonModel::dayOfCycle(int gameDay)
    {
        // Get the current day's placement in the cycle.
        int day = (gameDay - 1) % sDaysPerCycle;
        return day < 0 ? day + sDaysPerCycle : day;
    }

    float MoonModel::riseHour(int gameDay) const
    {
        if (mDailyIncrement == 0.0f)
            return 0.0f;

        // Skip enough increments that the rise hour maintains a 24-day cycle.
        float skippedIncrements = (sDaysPerCycle - std::abs(sDaysPerCycle / mDailyIncrement))
            * std::floor(static_cast<float>(gameDay + sStartIncrements - 1) / sDaysPerCycle);
        float riseHour = mDailyIncrement * (gameDay + sStartIncrements - 1 - skippedIncrements);

        // We need to wrap the moon's rise hour between about 0,24 or -24,0 depending on daily increment.
        riseHour = std::fmod(riseHour, 24.0f);
        if (mDailyIncrement < 0.0f && riseHour > sRiseHourEpsilon)
            riseHour -= 24.0f;

        if (mDailyIncrement >= 0.0f && riseHour <= sRiseHourEpsilon)
            riseHour += 24.0f;

        return riseHour;
    }

    float MoonModel::handoverHour(float prevRiseHour, float nextRiseHour) const
    {
        // The handover hour is the point where the moon's rise hour switches to the next day's.
        // This makes the moon "jump" from one position to another, so Morrowind waits
        // until the moon is invisible to make the transition.

        // Whether the time elapsed since the rise hour places the moon in an invisible hour range.
        auto isInvisibleHour = [&](float gameHour, float riseHour) {
            float travelled = hourOfDay(gameHour - riseHour);
            return travelled < hoursUntilVisible() || travelled >= hoursUntilInvisible() - sRiseHourEpsilon;
        };

        // Whether the moon is invisible by alpha or by fade angle at both the old and new positions.
        auto isInvisible = [&](float gameHour) {
            bool transparent = hourlyAlpha(gameHour) <= 0.0f;
            return (transparent || isInvisibleHour(gameHour, prevRiseHour))
                && (isInvisibleHour(gameHour, nextRiseHour) || (transparent && gameHour < mSunriseHour));
        };

        // Midnight is the earliest possible invisible time.
        if (isInvisible(0.0f))
            return 0.0f;

        // Get the moon fadeout point and both days' invisible times, then find the earliest.
        // Moon settings can lead to no invisible times, which means no handover.
        float daytimeFade = mFadeOutFinish - sOneMinute;
        float prevRiseInvisibleHour = hourOfDay(prevRiseHour + hoursUntilInvisible());
        float nextRiseInvisibleHour = hourOfDay(nextRiseHour + hoursUntilInvisible());

        float handover = 999.0f; // No handover
        if (daytimeFade >= 0.0f && isInvisible(daytimeFade))
            handover = daytimeFade;

        if (isInvisible(prevRiseInvisibleHour))
            handover = std::min(handover, prevRiseInvisibleHour);

        if (isInvisible(nextRiseInvisibleHour))
            handover = std::min(handover, nextRiseInvisibleHour);

        return handover;
    }

    inline float MoonModel::rotation(float hours) const
    {
        return mDegreesPerHour * hours;
    }

    inline float MoonModel::angle(float gameHour, float riseHour) const
    {
        // Morrowind's moons start travel on one side of the horizon (let's call it H-rise) and travel 180 degrees to
        // the opposite horizon (let's call it H-set). Upon reaching H-set, they reset to H-rise until the next moon
        // rise.

        // A rise hour past this game hour means the moon rose the day before.
        float travelled = gameHour - riseHour;
        if (travelled < 0.0f)
            travelled += 24.0f;

        // Absolute value to account for negative non-zero speed moons
        float rotationFromHorizon = rotation(travelled);
        return std::abs(rotationFromHorizon) < 180.0f ? rotationFromHorizon : 0.0f;
    }

    inline MWRender::MoonState::Phase MoonModel::phase(int gameDay, bool postHandover)
    {
        // Morrowind starts with a full moon on 16 Last Seed and then begins to wane 17 Last Seed, working on a 3 day
        // phase cycle.

        // The phase changes when the active rise hour changes.
        int phaseDay = postHandover ? gameDay + 1 : gameDay;

        return static_cast<MWRender::MoonState::Phase>((phaseDay / sDaysPerPhase) % sPhasesPerCycle);
    }

    inline float MoonModel::shadowBlend(float angle) const
    {
        // The Fade End Angle and Fade Start Angle describe a region where the moon transitions from a solid disk
        // that is roughly the color of the sky, to a textured surface.
        // Depending on the current angle, the following values describe the ratio between the textured moon
        // and the solid disk:
        // 1. From Fade End Angle 1 to Fade Start Angle 1 (during moon rise): 0..1
        // 2. From Fade Start Angle 1 to Fade Start Angle 2 (between moon rise and moon set): 1 (textured)
        // 3. From Fade Start Angle 2 to Fade End Angle 2 (during moon set): 1..0
        // 4. From Fade End Angle 2 to Fade End Angle 1 (between moon set and moon rise): 0 (solid disk)
        float fadeAngle = mFadeStartAngle - mFadeEndAngle;
        float fadeEndAngle2 = 180.0f - mFadeEndAngle;
        float fadeStartAngle2 = 180.0f - mFadeStartAngle;
        if ((angle >= mFadeEndAngle) && (angle < mFadeStartAngle))
            return (angle - mFadeEndAngle) / fadeAngle;
        else if ((angle >= mFadeStartAngle) && (angle < fadeStartAngle2))
            return 1.0f;
        else if ((angle >= fadeStartAngle2) && (angle < fadeEndAngle2))
            return (fadeEndAngle2 - angle) / fadeAngle;
        else
            return 0.0f;
    }

    inline float MoonModel::hourlyAlpha(float gameHour) const
    {
        // Morrowind culls the moon one minute before mFadeOutFinish, but only when the moon has
        // a transparent hour range. If #2 below is <= 0, the early minute is skipped.
        float adjustedFadeOutFinish = mFadeInStart > mFadeOutFinish ? mFadeOutFinish - sOneMinute : mFadeOutFinish;

        // The Fade Out Start / Finish and Fade In Start / Finish describe the hours at which the moon
        // appears and disappears.
        // Depending on the current hour, the following values describe how transparent the moon is.
        // 1. From Fade Out Start to Fade Out Finish: 1..0
        // 2. From Fade Out Finish to Fade In Start: 0 (transparent)
        // 3. From Fade In Start to Fade In Finish: 0..1
        // 4. From Fade In Finish to Fade Out Start: 1 (solid)
        if ((gameHour >= mFadeOutStart) && (gameHour < adjustedFadeOutFinish))
            return (adjustedFadeOutFinish - gameHour) / (adjustedFadeOutFinish - mFadeOutStart);
        else if ((gameHour >= adjustedFadeOutFinish) && (gameHour < mFadeInStart))
            return 0.0f;
        else if ((gameHour >= mFadeInStart) && (gameHour < mFadeInFinish))
            return (gameHour - mFadeInStart) / (mFadeInFinish - mFadeInStart);
        else
            return 1.0f;
    }

    inline float MoonModel::earlyMoonShadowAlpha(float angle) const
    {
        // A moon at the horizon has either not yet risen or has finished its arc.
        // A negative moonShadowEarlyFadeAngle1 keeps the horizon permanently lit.
        if (angle <= 0.0f && mFadeEndAngle >= mMoonShadowEarlyFadeAngle)
            return 0.0f;

        // The Moon Shadow Early Fade Angle describes an arc relative to Fade End Angle.
        // Depending on the current angle, the following values describe how transparent the moon is.
        // 1. From Moon Shadow Early Fade Angle 1 to Fade End Angle 1 (during moon rise): 0..1
        // 2. From Fade End Angle 1 to Fade End Angle 2 (between moon rise and moon set): 1 (solid)
        // 3. From Fade End Angle 2 to Moon Shadow Early Fade Angle 2 (during moon set): 1..0
        // 4. From Moon Shadow Early Fade Angle 2 to Moon Shadow Early Fade Angle 1: 0 (transparent)
        float moonShadowEarlyFadeAngle1 = mFadeEndAngle - mMoonShadowEarlyFadeAngle;
        float fadeEndAngle2 = 180.0f - mFadeEndAngle;
        float moonShadowEarlyFadeAngle2 = fadeEndAngle2 + mMoonShadowEarlyFadeAngle;
        if ((angle >= moonShadowEarlyFadeAngle1) && (angle < mFadeEndAngle))
            return (angle - moonShadowEarlyFadeAngle1) / mMoonShadowEarlyFadeAngle;
        else if ((angle >= mFadeEndAngle) && (angle < fadeEndAngle2))
            return 1.0f;
        else if ((angle >= fadeEndAngle2) && (angle < moonShadowEarlyFadeAngle2))
            return (moonShadowEarlyFadeAngle2 - angle) / mMoonShadowEarlyFadeAngle;
        else
            return 0.0f;
    }

    void WeatherStore::reset()
    {
        mPresentation.reset();
        if (mInitial.empty())
        {
            for (const Weather* weather : mShared)
                mInitial.push_back(*weather);
        }
        mShared.clear();
        mStatic.clear();
        for (const Weather& weather : mInitial)
            insertStatic(weather);
    }

    const Weather* WeatherStore::search(ESM::RefId id) const
    {
        const auto it = mStatic.find(id);
        if (it == mStatic.end())
            return nullptr;
        return &it->second;
    }

    const Weather* WeatherStore::find(ESM::RefId id) const
    {
        if (const Weather* weather = search(id))
            return weather;
        throw std::runtime_error("Weather " + id.toDebugString() + " not found");
    }

    Weather* WeatherStore::search(ESM::RefId id)
    {
        const auto* self = this;
        return const_cast<Weather*>(self->search(id));
    }

    Weather* WeatherStore::insertStatic(const Weather& item)
    {
        const auto [it, inserted] = mStatic.insert_or_assign(item.mId, item);
        Weather* ptr = &it->second;
        if (inserted)
            mShared.push_back(ptr);
        return ptr;
    }

    void WeatherStore::eraseStatic(ESM::RefId id)
    {
        const auto found = mStatic.find(id);
        if (found == mStatic.end())
            return;
        for (auto it = mShared.begin(); it != mShared.end(); ++it)
        {
            if ((*it)->mId == id)
            {
                mShared.erase(it);
                break;
            }
        }
        mStatic.erase(found);
    }

    std::vector<Moon> WeatherManager::getCurrentMoons(const TimeStamp& time) const
    {
        const auto makeMoon = [](std::string_view name, const MoonModel& model, const TimeStamp& timestamp) {
            const MWRender::MoonState state = model.calculateState(timestamp);
            return Moon{ name, state.mPhase, MWRender::MoonState::phaseToInt(state.mPhase), state.mMoonAlpha };
        };

        return { makeMoon("Masser", mMasser, time), makeMoon("Secunda", mSecunda, time) };
    }

    WeatherManager::WeatherManager(MWRender::RenderingManager& rendering, WeatherStore& weatherStore)
        : mRendering(rendering)
        , mSunriseTime(Fallback::Map::getFloat("Weather_Sunrise_Time"))
        , mSunsetTime(Fallback::Map::getFloat("Weather_Sunset_Time"))
        , mSunriseDuration(Fallback::Map::getFloat("Weather_Sunrise_Duration"))
        , mSunsetDuration(Fallback::Map::getFloat("Weather_Sunset_Duration"))
        , mSunPreSunsetTime(Fallback::Map::getFloat("Weather_Sun_Pre-Sunset_Time"))
        , mNightFade(0, 0, 0, 1)
        , mUnderwaterFog(Fallback::Map::getFloat("Water_UnderwaterSunriseFog"),
              Fallback::Map::getFloat("Water_UnderwaterDayFog"), Fallback::Map::getFloat("Water_UnderwaterSunsetFog"),
              Fallback::Map::getFloat("Water_UnderwaterNightFog"))
        , mWeatherStore(&weatherStore)
        , mMasser("Masser")
        , mSecunda("Secunda")
        , mWindSpeed(0.f)
        , mCurrentWindSpeed(0.f)
        , mNextWindSpeed(0.f)
        , mIsStorm(false)
        , mUseTorches(true)
        , mTransitionFactor(0)
        , mNightDayMode(Default)
    {
        mTimeSettings.mNightStart = mSunsetTime + mSunsetDuration;
        mTimeSettings.mNightEnd = mSunriseTime;
        mTimeSettings.mDayStart = mSunriseTime + mSunriseDuration;
        mTimeSettings.mDayEnd = mSunsetTime;

        mTimeSettings.addSetting("Sky");
        mTimeSettings.addSetting("Ambient");
        mTimeSettings.addSetting("Fog");
        mTimeSettings.addSetting("Sun");

        // Morrowind handles stars settings differently for other ones
        mTimeSettings.mStarsPostSunsetStart = Fallback::Map::getFloat("Weather_Stars_Post-Sunset_Start");
        mTimeSettings.mStarsPreSunriseFinish = Fallback::Map::getFloat("Weather_Stars_Pre-Sunrise_Finish");
        mTimeSettings.mStarsFadingDuration = Fallback::Map::getFloat("Weather_Stars_Fading_Duration");

        WeatherSetting starSetting = { mTimeSettings.mStarsPreSunriseFinish,
            mTimeSettings.mStarsFadingDuration - mTimeSettings.mStarsPreSunriseFinish,
            mTimeSettings.mStarsPostSunsetStart,
            mTimeSettings.mStarsFadingDuration - mTimeSettings.mStarsPostSunsetStart };

        mTimeSettings.mSunriseTransitions["Stars"] = starSetting;

        mWeatherStore->reset();
    }

    WeatherManager::~WeatherManager()
    {
        stopSounds();
    }

    float WeatherManager::calculateWindSpeed(const Weather& weather, float currentSpeed) const
    {
        float targetSpeed = std::min(8.0f * weather.mWindSpeed, 70.f);
        if (currentSpeed == 0.f)
            currentSpeed = targetSpeed;

        float multiplier = weather.mRainEffect.empty() ? 1.f : 0.5f;
        auto& prng = MWBase::Environment::get().getWorld()->getPrng();
        float updatedSpeed = (Misc::Rng::rollClosedProbability(prng) - 0.5f) * multiplier * targetSpeed + currentSpeed;

        if (updatedSpeed > 0.5f * targetSpeed && updatedSpeed < 2.f * targetSpeed)
            currentSpeed = updatedSpeed;

        return currentSpeed;
    }

    void WeatherManager::update(bool paused, const TimeStamp& time, bool isExterior)
    {
        const auto& frame = mWeatherStore->mPresentation;
        if (!frame)
        {
            // No CLIENT presentation yet. Never invent a forecast during scene startup.
            mRendering.setSkyEnabled(false);
            stopSounds();
            return;
        }
        mCurrentWeather = frame->mCurrent;
        mNextWeather = frame->mNext;
        mTransitionFactor = mNextWeather.empty() ? 0.f : 1.f - frame->mBlend;

        bool isDay = time.getHour() >= mSunriseTime && time.getHour() <= mTimeSettings.mNightStart;
        if (isExterior && !isDay)
            mNightDayMode = ExteriorNight;
        else if (!isExterior && isDay)
        {
            const Weather* current = mWeatherStore->search(mCurrentWeather);
            if (current != nullptr && current->mGlareView >= 0.5f)
                mNightDayMode = InteriorDay;
            else
                mNightDayMode = Default;
        }
        else
            mNightDayMode = Default;

        if (!isExterior)
        {
            mRendering.setSkyEnabled(false);
            stopSounds();
            mWindSpeed = 0.f;
            mCurrentWindSpeed = 0.f;
            mNextWindSpeed = 0.f;
            return;
        }

        const MWRender::WeatherResult result = calculateWeatherResult(*frame, time.getHour());

        if (!paused)
        {
            mWindSpeed = result.mWindSpeed;
            mCurrentWindSpeed = result.mCurrentWindSpeed;
            mNextWindSpeed = result.mNextWindSpeed;
        }

        mIsStorm = result.getIsStorm();
        mUseTorches = result.getUseTorches();

        // disable sun during night
        if (time.getHour() >= mTimeSettings.mNightStart || time.getHour() <= mSunriseTime)
            mRendering.getSkyManager()->sunDisable();
        else
            mRendering.getSkyManager()->sunEnable();

        // Update the sun direction.  Run it east to west at a fixed angle from overhead.
        // The sun's speed at day and night may differ, since mSunriseTime and mNightStart
        // mark when the sun is level with the horizon.
        {
            // Shift times into a 24-hour window beginning at mSunriseTime...
            float adjustedHour = time.getHour();
            float adjustedNightStart = mTimeSettings.mNightStart;
            if (time.getHour() < mSunriseTime)
                adjustedHour += 24.f;
            if (mTimeSettings.mNightStart < mSunriseTime)
                adjustedNightStart += 24.f;

            const bool isNight = adjustedHour >= adjustedNightStart;
            const float dayDuration = adjustedNightStart - mSunriseTime;
            const float nightDuration = 24.f - dayDuration;

            float orbit;
            if (!isNight)
            {
                float t = (adjustedHour - mSunriseTime) / dayDuration;
                orbit = 1.f - 2.f * t;
            }
            else
            {
                float t = (adjustedHour - adjustedNightStart) / nightDuration;
                orbit = 2.f * t - 1.f;
            }

            // Hardcoded constant from Morrowind
            const osg::Vec3f sunDir(-400.f * orbit, 75.f, -100.f);
            mRendering.setSunDirection(sunDir);
            mRendering.setNight(isNight);
        }

        float underwaterFog = mUnderwaterFog.getValue(time.getHour(), mTimeSettings, "Fog");

        float peakHour = mSunriseTime + (mTimeSettings.mNightStart - mSunriseTime) / 2;
        float glareFade = 1.f;
        if (time.getHour() < mSunriseTime || time.getHour() > mTimeSettings.mNightStart)
            glareFade = 0.f;
        else if (time.getHour() < peakHour)
            glareFade = 1.f - (peakHour - time.getHour()) / (peakHour - mSunriseTime);
        else
            glareFade = 1.f - (time.getHour() - peakHour) / (mTimeSettings.mNightStart - peakHour);

        mRendering.getSkyManager()->setGlareTimeOfDayFade(glareFade);

        mRendering.getSkyManager()->setMasserState(mMasser.calculateState(time));
        mRendering.getSkyManager()->setSecundaState(mSecunda.calculateState(time));

        mRendering.configureFog(
            result.mFogDepth, underwaterFog, result.mDLFogFactor, result.mDLFogOffset / 100.0f, result.mFogColor);
        mRendering.setAmbientColour(result.mAmbientColor);
        mRendering.setSunColour(result.mSunColor, result.mSunColor, result.mGlareView * glareFade);

        mRendering.getSkyManager()->setWeather(result);

        // Play sounds
        if (mPlayingAmbientSoundID != result.getAmbientLoopSoundID())
        {
            if (mAmbientSound)
            {
                MWBase::Environment::get().getSoundManager()->stopSound(mAmbientSound);
                mAmbientSound = nullptr;
            }
            mPlayingAmbientSoundID = result.getAmbientLoopSoundID();
            if (!mPlayingAmbientSoundID.empty())
                mAmbientSound = MWBase::Environment::get().getSoundManager()->playSound(mPlayingAmbientSoundID,
                    result.mAmbientSoundVolume, 1.0, MWSound::Type::Sfx, MWSound::PlayMode::Loop);
        }
        else if (mAmbientSound)
            mAmbientSound->setVolume(result.mAmbientSoundVolume);

        if (mPlayingRainSoundID != result.getRainLoopSoundID())
        {
            if (mRainSound)
            {
                MWBase::Environment::get().getSoundManager()->stopSound(mRainSound);
                mRainSound = nullptr;
            }
            mPlayingRainSoundID = result.getRainLoopSoundID();
            if (!mPlayingRainSoundID.empty())
                mRainSound = MWBase::Environment::get().getSoundManager()->playSound(
                    mPlayingRainSoundID, result.mAmbientSoundVolume, 1.0, MWSound::Type::Sfx, MWSound::PlayMode::Loop);
        }
        else if (mRainSound)
            mRainSound->setVolume(result.mAmbientSoundVolume);
    }

    void WeatherManager::stopSounds()
    {
        MWBase::SoundManager* sndMgr = MWBase::Environment::get().getSoundManager();
        if (mAmbientSound)
        {
            sndMgr->stopSound(mAmbientSound);
            mAmbientSound = nullptr;
        }
        mPlayingAmbientSoundID = ESM::RefId();

        if (mRainSound)
        {
            sndMgr->stopSound(mRainSound);
            mRainSound = nullptr;
        }
        mPlayingRainSoundID = ESM::RefId();
    }

    float WeatherManager::getWindSpeed() const
    {
        return mWindSpeed;
    }

    bool WeatherManager::isInStorm() const
    {
        return mIsStorm;
    }

    NightDayMode WeatherManager::getNightDayMode() const
    {
        return mNightDayMode;
    }

    bool WeatherManager::useTorches(float hour) const
    {
        bool isDark = hour < mSunriseTime || hour > mTimeSettings.mNightStart;

        return isDark && mUseTorches;
    }

    float WeatherManager::getSunPercentage(float hour) const
    {
        if (hour <= mTimeSettings.mNightEnd || hour >= mTimeSettings.mNightStart)
            return 0.f;
        else if (hour <= mTimeSettings.mDayStart)
            return (hour - mTimeSettings.mNightEnd) / mSunriseDuration;
        else if (hour > mTimeSettings.mDayEnd)
            return 1.f - ((hour - mTimeSettings.mDayEnd) / mSunsetDuration);
        return 1.f;
    }

    float WeatherManager::getSunVisibility() const
    {
        const Weather* currentWeather = mWeatherStore->search(mCurrentWeather);
        if (currentWeather == nullptr)
            return 0;
        if (const Weather* nextWeather = mWeatherStore->search(mNextWeather))
        {
            if (mTransitionFactor < nextWeather->mCloudsMaximumPercent)
            {
                float t = mTransitionFactor / nextWeather->mCloudsMaximumPercent;
                return (1.f - t) * currentWeather->mGlareView + t * nextWeather->mGlareView;
            }
        }
        return currentWeather->mGlareView;
    }

    void WeatherManager::clear()
    {
        stopSounds();
        mCurrentWeather = {};
        mNextWeather = {};
        mTransitionFactor = 0.f;
        mWindSpeed = 0.f;
        mCurrentWindSpeed = 0.f;
        mNextWindSpeed = 0.f;
        mIsStorm = false;
        mUseTorches = true;
        mNightDayMode = Default;
        mWeatherStore->reset();
    }

    MWRender::WeatherResult WeatherManager::calculateWeatherResult(
        const WeatherPresentation& frame, float gameHour) const
    {
        const auto* current = mWeatherStore->find(frame.mCurrent);
        const auto* next = mWeatherStore->search(frame.mNext);
        auto result = next ? calculateTransitionResult(*current, *next, frame.mBlend, gameHour)
                           : calculateResult(*current, gameHour);
        result.mStormDirection = frame.mDirection;
        result.mNextStormDirection = frame.mNextDirection;
        result.mStormParticleDirection = frame.mUseNextEffects ? frame.mNextDirection : frame.mDirection;
        result.mWeather = frame.mUseNextEffects && next ? next : current;
        result.mPrecipitationAlpha = frame.mIntensity;
        result.mAmbientSoundVolume = frame.mIntensity;
        result.mCloudBlendFactor = frame.mCloudBlend;
        const osg::Vec4f flashColor(frame.mFlash, frame.mFlash, frame.mFlash, 0.0f);
        result.mFogColor += flashColor;
        result.mAmbientColor += flashColor;
        result.mSunColor += flashColor;
        return result;
    }

    MWRender::WeatherResult WeatherManager::calculateResult(const Weather& current, const float gameHour) const
    {
        MWRender::WeatherResult result;

        result.mCloudTexture = current.mCloudTexture;
        result.mCloudBlendFactor = 0;
        result.mNextWindSpeed = 0;
        result.mWindSpeed = result.mCurrentWindSpeed = calculateWindSpeed(current, mWindSpeed);
        result.mBaseWindSpeed = current.mWindSpeed;

        result.mCloudSpeed = current.mCloudSpeed;
        result.mGlareView = current.mGlareView;
        result.mWeather = &current;
        result.mAmbientSoundVolume = 1.f;
        result.mPrecipitationAlpha = 1.f;

        result.mNight = (gameHour < mSunriseTime
            || gameHour
                > mTimeSettings.mNightStart + mTimeSettings.mStarsPostSunsetStart - mTimeSettings.mStarsFadingDuration);

        result.mFogDepth = current.mLandFogDepth.getValue(gameHour, mTimeSettings, "Fog");
        result.mFogColor = current.mFogColor.getValue(gameHour, mTimeSettings, "Fog");
        result.mAmbientColor = current.mAmbientColor.getValue(gameHour, mTimeSettings, "Ambient");
        result.mSunColor = current.mSunColor.getValue(gameHour, mTimeSettings, "Sun");
        result.mSkyColor = current.mSkyColor.getValue(gameHour, mTimeSettings, "Sky");
        result.mNightFade = mNightFade.getValue(gameHour, mTimeSettings, "Stars");
        result.mDLFogFactor = current.mDL.FogFactor;
        result.mDLFogOffset = current.mDL.FogOffset;

        WeatherSetting setting = mTimeSettings.getSetting("Sun");
        float preSunsetTime = setting.mPreSunsetTime;

        if (gameHour >= mTimeSettings.mDayEnd - preSunsetTime)
        {
            float factor = 1.f;
            if (preSunsetTime > 0)
                factor = (gameHour - (mTimeSettings.mDayEnd - preSunsetTime)) / preSunsetTime;
            factor = std::min(1.f, factor);
            result.mSunDiscColor = lerp(osg::Vec4f(1, 1, 1, 1), current.mSunDiscSunsetColor, factor);
            // The SunDiscSunsetColor in the INI isn't exactly the resulting color on screen, most likely because
            // MW applied the color to the ambient term as well. After the ambient and emissive terms are added
            // together, the fixed pipeline would then clamp the total lighting to (1,1,1). A noticeable change in color
            // tone can be observed when only one of the color components gets clamped. Unfortunately that means we
            // can't use the INI color as is, have to replicate the above nonsense.
            result.mSunDiscColor
                = result.mSunDiscColor + osg::componentMultiply(result.mSunDiscColor, result.mAmbientColor);
            for (int i = 0; i < 3; ++i)
                result.mSunDiscColor[i] = std::min(1.f, result.mSunDiscColor[i]);
        }
        else
            result.mSunDiscColor = osg::Vec4f(1, 1, 1, 1);

        if (gameHour >= mTimeSettings.mDayEnd)
        {
            // sunset
            float fade = std::min(
                1.f, (gameHour - mTimeSettings.mDayEnd) / (mTimeSettings.mNightStart - mTimeSettings.mDayEnd));
            fade = fade * fade;
            result.mSunDiscColor.a() = 1.f - fade;
        }
        else if (gameHour >= mTimeSettings.mNightEnd && gameHour <= mTimeSettings.mNightEnd + mSunriseDuration / 2.f)
        {
            // sunrise
            result.mSunDiscColor.a() = gameHour - mTimeSettings.mNightEnd;
        }
        else
            result.mSunDiscColor.a() = 1;

        result.mStormDirection = current.mStormDirection;
        result.mStormDirection.normalize();
        result.mStormParticleDirection = result.mStormDirection;
        return result;
    }

    MWRender::WeatherResult WeatherManager::calculateTransitionResult(
        const Weather& currentWeather, const Weather& nextWeather, const float factor, const float gameHour) const
    {
        const MWRender::WeatherResult current = calculateResult(currentWeather, gameHour);
        const MWRender::WeatherResult other = calculateResult(nextWeather, gameHour);
        MWRender::WeatherResult result;

        result.mStormDirection = current.mStormDirection;
        result.mNextStormDirection = other.mStormDirection;

        result.mCloudTexture = current.mCloudTexture;
        result.mNextCloudTexture = other.mCloudTexture;

        result.mFogColor = lerp(current.mFogColor, other.mFogColor, factor);
        result.mSunColor = lerp(current.mSunColor, other.mSunColor, factor);
        result.mSkyColor = lerp(current.mSkyColor, other.mSkyColor, factor);

        result.mAmbientColor = lerp(current.mAmbientColor, other.mAmbientColor, factor);
        result.mSunDiscColor = lerp(current.mSunDiscColor, other.mSunDiscColor, factor);
        result.mFogDepth = lerp(current.mFogDepth, other.mFogDepth, factor);
        result.mDLFogFactor = lerp(current.mDLFogFactor, other.mDLFogFactor, factor);
        result.mDLFogOffset = lerp(current.mDLFogOffset, other.mDLFogOffset, factor);

        result.mCurrentWindSpeed = calculateWindSpeed(currentWeather, mCurrentWindSpeed);
        result.mNextWindSpeed = calculateWindSpeed(nextWeather, mNextWindSpeed);
        result.mBaseWindSpeed = lerp(current.mBaseWindSpeed, other.mBaseWindSpeed, factor);

        result.mWindSpeed = lerp(result.mCurrentWindSpeed, result.mNextWindSpeed, factor);
        result.mCloudSpeed = lerp(current.mCloudSpeed, other.mCloudSpeed, factor);
        result.mGlareView = lerp(current.mGlareView, other.mGlareView, factor);
        result.mNightFade = lerp(current.mNightFade, other.mNightFade, factor);

        result.mNight = current.mNight;
        return result;
    }
}
