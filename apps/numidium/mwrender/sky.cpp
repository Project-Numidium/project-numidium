#include "sky.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <random>


#include <components/fallback/fallback.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/datetimemanager.hpp"
#include "../mwworld/weather.hpp"

#include "animblendcontroller.hpp"
#include "worldpresenter.hpp"
#include "vismask.hpp"

namespace MWRender
{
    namespace
    {
        enum class Layer
        {
            Atmosphere,
            Clouds,
            Stars
        };

        // These alpha ramps are implicit in the original dome topology. Never edit a cached NIF.
        std::shared_ptr<Resource::SceneModel> dome(
            Resource::SceneManager& manager, VFS::Path::NormalizedView path, Layer layer)
        {
            auto model = manager.getSceneModel(path)->instantiate();
            for (auto& node : model->mScene.mNodes)
            {
                if (!node.mMesh)
                    continue;
                auto mesh = std::make_shared<Render::Mesh>(*node.mMesh);
                mesh->mColors.resize(mesh->mPositions.size(), glm::vec4(1.f));
                for (size_t i = 0; i < mesh->mColors.size(); ++i)
                {
                    float alpha = 1.f;
                    if (layer == Layer::Atmosphere)
                        alpha = i % 2 ? 0.f : 1.f;
                    else if (layer == Layer::Clouds)
                        alpha = i >= 49 && i <= 64 ? 0.f : (i >= 33 && i <= 48 ? .25098f : 1.f);
                    else
                        alpha = mesh->mColors[i].r == 1.f ? 1.f : 0.f;
                    mesh->mColors[i] = glm::vec4(0, 0, 0, alpha);
                }
                node.mMesh = std::move(mesh);
            }
            return model;
        }

        Misc::Vec3f cloudAxis(const Misc::Vec3f& direction)
        {
            Misc::Rotation rotation;
            if (direction.length2() > 0.f)
                rotation = Misc::Rotation::between(MWWorld::Weather::defaultDirection(), direction);
            return rotation * Misc::Vec3f(1, 0, 0);
        }

        ExteriorFrame::Moon moon(const MoonState& state, float size, const Misc::Vec4f& tint, float glare)
        {
            constexpr std::string_view phases[]{ "full", "three_wan", "half_wan", "one_wan", "new", "one_wax",
                "half_wax", "three_wax" };
            if (state.mPhase == MoonState::Phase::Unspecified || size <= 0.f)
                return {};
            const auto rotation = Misc::Rotation(glm::radians(state.mRotationFromHorizon), Misc::Vec3f(1, 0, 0))
                * Misc::Rotation(glm::radians(state.mRotationFromNorth), Misc::Vec3f(0, 0, 1));
            const auto direction = rotation * Misc::Vec3f(0, 1, 0);
            const auto right = rotation * Misc::Vec3f(1, 0, 0);
            // The original billboard is 450 units wide at a distance of 1000.
            return { phases[static_cast<size_t>(state.mPhase)],
                { direction.x(), direction.y(), direction.z(), .45f * size / 115.f },
                { right.x(), right.y(), right.z(), state.mShadowBlend },
                { tint.r(), tint.g(), tint.b(), state.mMoonAlpha * glare },
                MoonState::phaseToInt(state.mPhase) / 4.f };
        }

        Misc::Vec3f wrap(Misc::Vec3f position, const Misc::Vec3f& range)
        {
            for (int i = 0; i < 3; ++i)
                if (range[i] > 0.f)
                    position[i] -= range[i] * std::floor(position[i] / range[i] + .5f);
            return position;
        }
    }

    struct SkyManager::Rain
    {
        struct Drop
        {
            Misc::Vec3f mPosition;
            float mAge, mSize;
        };
        std::minstd_rand mRandom;
        std::vector<Drop> mDrops;
        float mRemainder = 0;
        SceneUtil::PlacementPtr mRoot = std::make_shared<SceneUtil::Placement>();
        std::shared_ptr<Render::StaticModel> mModel = std::make_shared<Render::StaticModel>();

        explicit Rain(Resource::ImageManager& images)
        {
            auto& node = mModel->mScene.mNodes.emplace_back();
            mModel->mScene.mRoots.push_back(0);
            node.mParticles = std::make_unique<std::vector<Render::Particle>>();
            node.mSurface = std::make_unique<Render::Surface>();
            node.mSurface->mBase = images.getImage(VFS::Path::NormalizedView("textures/tx_raindrop_01.dds"));
            node.mSurface->mBlend = true;
            mRoot->setNodeMask(Mask_WeatherParticles);
            mRoot->setStaticModel(mModel, true);
        }

        void update(const SkyManager& sky, float dt, const Misc::Vec3f& movement)
        {
            auto& particles = *mModel->mScene.mNodes.front().mParticles;
            particles.clear();
            const Misc::Vec3f range(
                sky.mRainDiameter, sky.mRainDiameter, (sky.mRainMinHeight + sky.mRainMaxHeight) * .5f);
            const float angle = -std::atan(sky.mWindSpeed / 50.f);
            const float sine = std::sin(angle), cosine = std::cos(angle);
            const Misc::Vec3f velocity(0, sky.mRainSpeed * sine, -sky.mRainSpeed / cosine);
            std::erase_if(mDrops, [&](Drop& d) {
                d.mPosition = wrap(d.mPosition + velocity * dt - movement, range);
                d.mAge += dt;
                return d.mAge >= 1.f;
            });
            if (sky.mRainEntranceSpeed > 0.f)
                mRemainder += std::min(dt, .2f) * 20.f * sky.mRainMaxRaindrops / sky.mRainEntranceSpeed;
            std::uniform_real_distribution<float> random;
            // A malformed entrance time must not produce an unbounded allocation.
            constexpr size_t maxSprites = 65536;
            if (!std::isfinite(mRemainder))
                mRemainder = 0.f;
            const auto count
                = static_cast<size_t>(std::clamp(mRemainder, 0.f, static_cast<float>(maxSprites - mDrops.size())));
            mRemainder -= std::floor(mRemainder);
            for (size_t i = 0; i < count; ++i)
            {
                Misc::Vec3f position;
                for (int axis = 0; axis < 3; ++axis)
                    position[axis] = (random(mRandom) - .5f) * range[axis];
                mDrops.push_back({ position, 0.f, 5.f + 10.f * random(mRandom) });
            }
            for (const auto& [pos, age, size] : mDrops)
                particles.push_back({ { pos.x(), pos.y(), pos.z(), size }, { 1, 1, 1, sky.mPrecipitationAlpha * .6f },
                    { 0, 0, 1, 1 }, { .1f, 0, 0, 1 }, { 0, sine, -cosine, 0 } });
        }
    };

    struct SkyManager::WeatherEffect
    {
        SceneUtil::PlacementPtr mRoot = std::make_shared<SceneUtil::Placement>();
        SceneUtil::ActorBindings mBindings;
        AnimationPose mPose;
        double mTime = 0.;
        Misc::Vec3f mOffset;

        explicit WeatherEffect(const Resource::SceneModel& source)
            : mBindings(source.instantiate())
            , mPose(mBindings)
        {
            mRoot->setNodeMask(Mask_WeatherParticles);
        }

        void update(float dt, const Misc::Vec3f& movement, bool occlusion, float opacity)
        {
            mTime += dt;
            mPose.update(mTime, glm::vec3(0), static_cast<float>(mTime));
            const Misc::Vec3f range(1024, 1024, 800);
            if (occlusion)
                mOffset = wrap(mOffset - mRoot->getAttitude().inverse() * movement, range);
            // Controllers regenerate sprites on every sample. Apply weather only to this frame's output.
            for (auto& node : mBindings.model()->mScene.mNodes)
                if (node.mParticles)
                    for (auto& p : *node.mParticles)
                    {
                        auto& v = p.mPositionSize;
                        if (occlusion)
                        {
                            const auto pos = wrap(Misc::Vec3f(v[0], v[1], v[2]) + mOffset, range);
                            v = { pos.x(), pos.y(), pos.z(), v[3] };
                        }
                        p.mColor[3] *= opacity;
                    }
            mRoot->setStaticModel(mBindings.presentation(), true);
        }
    };

    SkyManager::SkyManager(Resource::SceneManager* sceneManager)
        : mSceneManager(sceneManager)
        , mCloudAnimationTimer(0.f)
        , mStormParticleDirection(MWWorld::Weather::defaultDirection())
        , mStormDirection(MWWorld::Weather::defaultDirection())
        , mCloudBlendFactor(0.f)
        , mCloudSpeed(0.f)
        , mStarsOpacity(0.f)
        , mRainSpeed(0.f)
        , mRainDiameter(0.f)
        , mRainMinHeight(0.f)
        , mRainMaxHeight(0.f)
        , mRainEntranceSpeed(1.f)
        , mRainMaxRaindrops(0)
        , mWindSpeed(0.f)
        , mBaseWindSpeed(0.f)
        , mPrecipitationAlpha(0.f)
        , mTimescaleClouds(Fallback::Map::getBool("Weather_Timescale_Clouds"))
    {

        mWeatherSource = std::make_shared<SceneUtil::PlacementSource>();
    }

    SkyManager::~SkyManager() = default;

    void SkyManager::create()
    {
        const auto& models = Settings::models();
        auto sky = dome(*mSceneManager, models.mSkyatmosphere.get(), Layer::Atmosphere);
        auto clouds = dome(*mSceneManager, models.mSkyclouds.get(), Layer::Clouds);
        mAtmosphereData = { sky, &sky->mScene };
        mCloudData = { clouds, &clouds->mScene };
        mStars = std::make_shared<SceneUtil::Placement>();
        mStars->setNodeMask(Mask_Sky);
        mStars->setStaticModel(dome(*mSceneManager,
                                   mSceneManager->getVFS()->exists(models.mSkynight02.get()) ? models.mSkynight02.get()
                                                                                             : models.mSkynight01.get(),
                                   Layer::Stars),
            true);
        mCreated = true;
    }
    int SkyManager::getMasserPhase() const
    {
        if (!mCreated)
            return 0;
        return MoonState::phaseToInt(mMasser.mPhase);
    }

    int SkyManager::getSecundaPhase() const
    {
        if (!mCreated)
            return 0;
        return MoonState::phaseToInt(mSecunda.mPhase);
    }

    bool SkyManager::isEnabled()
    {
        return mEnabled;
    }

    bool SkyManager::hasRain() const
    {
        return mRain != nullptr;
    }

    bool SkyManager::getRainRipplesEnabled() const
    {
        return mEnabled && mRipplesEnabled;
    }

    float SkyManager::getPrecipitationAlpha() const
    {
        return mPrecipitationAlpha;
    }

    void SkyManager::update(float duration, const Misc::Vec3f& eye)
    {
        if (!mEnabled || !mCreated)
            return;

        const MWWorld::DateTimeManager& timeManager = *MWBase::Environment::get().getWorld()->getTimeManager();

        // UV Scroll the clouds
        float cloudDelta = duration * mCloudSpeed / 400.f;
        if (mTimescaleClouds)
            cloudDelta *= timeManager.getGameTimeScale() / 60.f;

        mCloudAnimationTimer += cloudDelta;
        if (mCloudAnimationTimer >= 4.f)
            mCloudAnimationTimer -= 4.f;

        if (mStarsOpacity > 0)
        {
            // morrowind rotates the stars counter-clockwise (from player pov) by 360 degrees every 4 days
            const double rollAngle = timeManager.getGameTime() * glm::radians(-360.0) / (3600.0 * 96.0);
            mStars->setAttitude(Misc::Rotation(rollAngle, Misc::Vec3f(0, 0, 1)));
        }
        const auto movement = eye - mEye;
        mEye = eye;
        if (mRain)
            mRain->update(*this, duration, movement);
        if (mEffect)
            mEffect->update(duration, movement, mParticleOcclusion, mPrecipitationAlpha);
    }

    void SkyManager::setEnabled(bool enabled)
    {
        if (enabled && !mCreated)
            create();
        if (!enabled)
        {
            mEffect.reset();
            mRain.reset();
            mCurrentParticleEffect.clear();
            mWeatherSource->setRoots({});
        }
        mEnabled = enabled;
    }

    void SkyManager::setMoonColour(bool red)
    {
        mRedMoon = red;
    }

    void SkyManager::setWeather(const WeatherResult& weather)
    {
        mStormParticleDirection = weather.mStormParticleDirection;
        if (!mCreated)
            return;

        mRainEntranceSpeed = weather.getRainEntranceSpeed();
        mRainMaxRaindrops = weather.getRainMaxRaindrops();
        mRainDiameter = weather.getRainDiameter();
        mRainMinHeight = weather.getRainMinHeight();
        mRainMaxHeight = weather.getRainMaxHeight();
        mRainSpeed = weather.getRainSpeed();
        mWindSpeed = weather.mWindSpeed;
        mBaseWindSpeed = weather.mBaseWindSpeed;
        mRipplesEnabled = weather.getRipplesEnabled();

        if (weather.getRainEffect().empty())
            mRain.reset();
        else if (!mRain)
            mRain = std::make_unique<Rain>(*mSceneManager->getImageManager());

        if (mCurrentParticleEffect != weather.getParticleEffect()
            || mParticleOcclusion != weather.getOcclusionEnabled())
        {
            mCurrentParticleEffect = weather.getParticleEffect();
            mParticleOcclusion = weather.getOcclusionEnabled();
            mEffect.reset();
            if (!mCurrentParticleEffect.empty())
                mEffect = std::make_unique<WeatherEffect>(*mSceneManager->getSceneModel(mCurrentParticleEffect));
        }
        if (mEffect)
        {
            Misc::Rotation rotation;
            if (weather.getIsStorm())
                rotation = Misc::Rotation::between(weather.getStormParticleRotation(), mStormParticleDirection);
            mEffect->mRoot->setAttitude(rotation);
        }
        mClouds = weather.mCloudTexture;
        mNextClouds = weather.mNextCloudTexture;
        mStormDirection = weather.mStormDirection;
        mNextStormDirection = weather.mNextStormDirection;
        mCloudBlendFactor = std::clamp(weather.mCloudBlendFactor, 0.f, 1.f);
        mCloudColour = weather.mFogColor;
        mSkyColour = weather.mSkyColor;
        mCloudSpeed = weather.mCloudSpeed;
        mGlare = weather.mGlareView;
        mSunDisc = weather.mSunDiscColor;
        mSunDisc.a() *= mGlare;
        mStarsOpacity = weather.mNight ? weather.mNightFade * mGlare : 0.f;
        mPrecipitationAlpha = weather.mPrecipitationAlpha;
    }
    void SkyManager::describeSky(ExteriorFrame& frame, unsigned mask) const
    {
        if (!mCreated || !mEnabled)
            return;
        frame.mSkyEnabled = true;
        frame.mAtmosphere = mAtmosphereData;
        std::vector<SceneUtil::PlacementPtr> weather;
        // The visible solar orbit and the directional light can differ.
        frame.mSunDirection = { mSunDirection.x(), mSunDirection.y(), mSunDirection.z(), 0.f };
        frame.mSunDisc = { mSunDisc.r(), mSunDisc.g(), mSunDisc.b(), mSunVisible ? mSunDisc.a() : 0.f };
        frame.mClouds = mCloudData;
        if (!frame.mUnderwater && mStarsOpacity > 0.f)
        {
            frame.mStars = true;
            weather.push_back(mStars);
            frame.mStarOpacity = mStarsOpacity;
        }
        frame.mCloudMap = mClouds.value();
        frame.mNextCloudMap = mNextClouds.value();
        frame.mCloudBlend = mCloudBlendFactor;
        frame.mCloudOffset = mCloudAnimationTimer;
        const auto current = cloudAxis(mStormDirection);
        const auto next = cloudAxis(mNextStormDirection);
        frame.mCloudRotation = { current.x(), current.y(), next.x(), next.y() };
        frame.mSky = { mSkyColour.r(), mSkyColour.g(), mSkyColour.b(), 1.f };
        frame.mCloudTint = { mCloudColour.r() + .13f, mCloudColour.g() + .13f, mCloudColour.b() + .13f, 1.f };
        frame.mWind = mBaseWindSpeed;
        frame.mRain = mRipplesEnabled ? mPrecipitationAlpha : 0.f;

        if (!frame.mUnderwater)
        {
            const Misc::Vec4f white(1, 1, 1, 1);
            frame.mMoons[0] = moon(mMasser, Fallback::Map::getFloat("Moons_Masser_Size"), white, mGlare);
            frame.mMoons[1] = moon(mSecunda, Fallback::Map::getFloat("Moons_Secunda_Size"),
                mRedMoon ? Fallback::Map::getColour("Moons_Script_Color") : white, mGlare);
            if (mRain)
                weather.push_back(mRain->mRoot);
            if (mEffect)
                weather.push_back(mEffect->mRoot);
        }
        mWeatherSource->setRoots(weather, mask);
        frame.mWeather = mWeatherSource;
    }

    float SkyManager::getBaseWindSpeed() const
    {
        if (!mCreated)
            return 0.f;

        return mBaseWindSpeed;
    }

    void SkyManager::sunEnable()
    {
        if (!mCreated)
            return;

        mSunVisible = true;
    }

    void SkyManager::sunDisable()
    {
        if (!mCreated)
            return;

        mSunVisible = false;
    }

    void SkyManager::setSunDirection(const Misc::Vec3f& direction)
    {
        if (!mCreated)
            return;

        mSunDirection = direction;
    }

    void SkyManager::setMasserState(const MoonState& state)
    {
        if (!mCreated)
            return;

        mMasser = state;
    }

    void SkyManager::setSecundaState(const MoonState& state)
    {
        if (!mCreated)
            return;

        mSecunda = state;
    }

    void SkyManager::listAssetsToPreload(
        std::vector<VFS::Path::Normalized>& models, std::vector<VFS::Path::Normalized>& textures)
    {
        models.push_back(Settings::models().mSkyatmosphere);
        if (mSceneManager->getVFS()->exists(Settings::models().mSkynight02.get()))
            models.push_back(Settings::models().mSkynight02);
        models.push_back(Settings::models().mSkynight01);
        models.push_back(Settings::models().mSkyclouds);

        textures.emplace_back("textures/tx_mooncircle_full_s.dds");
        textures.emplace_back("textures/tx_mooncircle_full_m.dds");

        textures.emplace_back("textures/tx_masser_new.dds");
        textures.emplace_back("textures/tx_masser_one_wax.dds");
        textures.emplace_back("textures/tx_masser_half_wax.dds");
        textures.emplace_back("textures/tx_masser_three_wax.dds");
        textures.emplace_back("textures/tx_masser_one_wan.dds");
        textures.emplace_back("textures/tx_masser_half_wan.dds");
        textures.emplace_back("textures/tx_masser_three_wan.dds");
        textures.emplace_back("textures/tx_masser_full.dds");

        textures.emplace_back("textures/tx_secunda_new.dds");
        textures.emplace_back("textures/tx_secunda_one_wax.dds");
        textures.emplace_back("textures/tx_secunda_half_wax.dds");
        textures.emplace_back("textures/tx_secunda_three_wax.dds");
        textures.emplace_back("textures/tx_secunda_one_wan.dds");
        textures.emplace_back("textures/tx_secunda_half_wan.dds");
        textures.emplace_back("textures/tx_secunda_three_wan.dds");
        textures.emplace_back("textures/tx_secunda_full.dds");

        textures.emplace_back("textures/tx_sun_05.dds");
        textures.emplace_back("textures/tx_sun_flash_grey_05.dds");

        textures.emplace_back("textures/tx_raindrop_01.dds");
    }
}
