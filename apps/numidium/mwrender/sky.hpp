#ifndef NUMIDIUM_MWRENDER_SKY_H
#define NUMIDIUM_MWRENDER_SKY_H

#include <components/misc/vector.hpp>
#include <memory>
#include <string>
#include <vector>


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

        void update(float duration, const Misc::Vec3f& eye);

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

        Misc::Vec3f getStormParticleDirection() const { return mStormParticleDirection; }

        void setSunDirection(const Misc::Vec3f& direction);

        void setMasserState(const MoonState& state);
        void setSecundaState(const MoonState& state);

        void listAssetsToPreload(
            std::vector<VFS::Path::Normalized>& models, std::vector<VFS::Path::Normalized>& textures);

        float getBaseWindSpeed() const;

        void describeSky(ExteriorFrame& frame, unsigned mask) const;
        Misc::Vec4f getSkyColor() const { return mSkyColour; }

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
        Misc::Vec3f mEye;
        Misc::Vec3f mSunDirection;
        Misc::Vec4f mSunDisc;
        bool mSunVisible = true;
        MoonState mMasser{}, mSecunda{};
        float mGlare = 0.f;
        bool mRedMoon = false;

        float mCloudAnimationTimer;

        // particle system rotation is independent of cloud rotation internally
        Misc::Vec3f mStormParticleDirection;
        Misc::Vec3f mStormDirection;
        Misc::Vec3f mNextStormDirection;

        // remember some settings so we don't have to apply them again if they didn't change
        VFS::Path::Normalized mClouds;
        VFS::Path::Normalized mNextClouds;
        VFS::Path::Normalized mCurrentParticleEffect;
        float mCloudBlendFactor;
        float mCloudSpeed;
        float mStarsOpacity;
        Misc::Vec4f mCloudColour;
        Misc::Vec4f mSkyColour;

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
