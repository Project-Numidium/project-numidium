#ifndef NUMIDIUM_MWRENDER_SKY_H
#define NUMIDIUM_MWRENDER_SKY_H

#include <memory>
#include <string>
#include <vector>

#include <osg/Vec4f>

#include "skyutil.hpp"

namespace Resource
{
    class SceneManager;
}

namespace SceneUtil
{
    class Placement;
    class PlacementSource;
}

namespace Render
{
    struct Hierarchy;
}

namespace MWRender
{
    struct ExteriorFrame;

    class SkyManager
    {
    public:
        explicit SkyManager(Resource::SceneManager* sceneManager);
        ~SkyManager();

        void update(float duration, const osg::Vec3f& eye);

        void setEnabled(bool enabled);

        int getMasserPhase() const;
        ///< 0 new moon, 1 waxing or waning cresecent, 2 waxing or waning half,
        /// 3 waxing or waning gibbous, 4 full moon

        int getSecundaPhase() const;
        ///< 0 new moon, 1 waxing or waning cresecent, 2 waxing or waning half,
        /// 3 waxing or waning gibbous, 4 full moon

        void setMoonColour(bool red);
        ///< change Secunda colour to red

        void setWeather(const WeatherResult& weather);

        void sunEnable();

        void sunDisable();

        bool isEnabled();

        bool hasRain() const;

        bool getRainRipplesEnabled() const;

        float getPrecipitationAlpha() const;

        osg::Vec3f getStormParticleDirection() const { return mStormParticleDirection; }

        void setSunDirection(const osg::Vec3f& direction);

        void setMasserState(const MoonState& state);
        void setSecundaState(const MoonState& state);

        void listAssetsToPreload(
            std::vector<VFS::Path::Normalized>& models, std::vector<VFS::Path::Normalized>& textures);

        float getBaseWindSpeed() const;

        void describeSky(ExteriorFrame& frame, unsigned mask) const;
        osg::Vec4f getSkyColor() const { return mSkyColour; }

    private:
        struct Rain;
        struct WeatherEffect;

        void create();
        Resource::SceneManager* mSceneManager;
        std::shared_ptr<const Render::Hierarchy> mAtmosphereData, mCloudData;
        std::shared_ptr<SceneUtil::PlacementSource> mWeatherSource;
        std::shared_ptr<SceneUtil::Placement> mStars;
        std::unique_ptr<Rain> mRain;
        std::unique_ptr<WeatherEffect> mEffect;
        osg::Vec3f mEye;
        osg::Vec3f mSunDirection;
        osg::Vec4f mSunDisc;
        bool mSunVisible = true;
        MoonState mMasser{}, mSecunda{};
        float mGlare = 0.f;
        bool mRedMoon = false;

        float mCloudAnimationTimer;

        // particle system rotation is independent of cloud rotation internally
        osg::Vec3f mStormParticleDirection;
        osg::Vec3f mStormDirection;
        osg::Vec3f mNextStormDirection;

        // remember some settings so we don't have to apply them again if they didn't change
        VFS::Path::Normalized mClouds;
        VFS::Path::Normalized mNextClouds;
        VFS::Path::Normalized mCurrentParticleEffect;
        float mCloudBlendFactor;
        float mCloudSpeed;
        float mStarsOpacity;
        osg::Vec4f mCloudColour;
        osg::Vec4f mSkyColour;

        float mRainSpeed;
        float mRainDiameter;
        float mRainMinHeight;
        float mRainMaxHeight;
        float mRainEntranceSpeed;
        int mRainMaxRaindrops;
        float mWindSpeed;
        float mBaseWindSpeed;

        float mPrecipitationAlpha;



        bool mParticleOcclusion = false;
        bool mCreated = false;
        bool mTimescaleClouds;
        bool mRipplesEnabled = false;
        bool mEnabled = true;
    };
}

#endif
