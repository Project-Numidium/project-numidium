#ifndef NUMIDIUM_MWRENDER_SKYUTIL_H
#define NUMIDIUM_MWRENDER_SKYUTIL_H

#include <osg/Vec3f>
#include <osg/Vec4f>

#include <components/esm/refid.hpp>
#include <components/vfs/pathutil.hpp>

namespace MWWorld
{
    class Weather;
}

namespace MWRender
{
    struct WeatherResult
    {
        VFS::Path::NormalizedView mCloudTexture;
        VFS::Path::NormalizedView mNextCloudTexture;

        osg::Vec4f mFogColor;
        osg::Vec4f mAmbientColor;
        osg::Vec4f mSkyColor;
        // sun light color
        osg::Vec4f mSunColor;
        // alpha is the sun transparency
        osg::Vec4f mSunDiscColor;

        const MWWorld::Weather* mWeather{};

        osg::Vec3f mStormDirection;
        osg::Vec3f mStormParticleDirection;
        osg::Vec3f mNextStormDirection;

        float mCloudBlendFactor{};
        float mFogDepth{};
        float mDLFogFactor{};
        float mDLFogOffset{};
        float mWindSpeed{};
        float mBaseWindSpeed{};
        float mCurrentWindSpeed{};
        float mNextWindSpeed{};
        float mCloudSpeed{};
        float mGlareView{};
        float mNightFade{}; // fading factor for night skybox
        float mAmbientSoundVolume{};
        float mPrecipitationAlpha{};

        bool mNight{}; // use night skybox

        VFS::Path::NormalizedView getParticleEffect() const;
        osg::Vec3f getStormParticleRotation() const;
        VFS::Path::NormalizedView getRainEffect() const;
        float getRainSpeed() const;
        float getRainEntranceSpeed() const;
        ESM::RefId getAmbientLoopSoundID() const;
        ESM::RefId getRainLoopSoundID() const;
        float getRainDiameter() const;
        float getRainMinHeight() const;
        float getRainMaxHeight() const;
        int getRainMaxRaindrops() const;
        bool getIsStorm() const;
        bool getOcclusionEnabled() const;
        bool getRipplesEnabled() const;
        bool getUseTorches() const;
    };

    struct MoonState
    {
        enum class Phase
        {
            Full,
            WaningGibbous,
            ThirdQuarter,
            WaningCrescent,
            New,
            WaxingCrescent,
            FirstQuarter,
            WaxingGibbous,
            Unspecified
        };

        static constexpr unsigned int phaseToInt(Phase phase)
        {
            switch (phase)
            {
                case Phase::New:
                    return 0;
                case Phase::WaxingCrescent:
                case Phase::WaningCrescent:
                    return 1;
                case Phase::FirstQuarter:
                case Phase::ThirdQuarter:
                    return 2;
                case Phase::WaxingGibbous:
                case Phase::WaningGibbous:
                    return 3;
                case Phase::Full:
                    return 4;
                case Phase::Unspecified:
                    return 0;
            }
            return 0;
        }

        float mRotationFromHorizon;
        float mRotationFromNorth;
        Phase mPhase;
        float mShadowBlend;
        float mMoonAlpha;
    };
}
#endif
