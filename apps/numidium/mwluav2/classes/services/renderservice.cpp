#include "renderservice.hpp"
#include <components/misc/vector.hpp>

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/render/lighting.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/viewportprojection.hpp>
#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwworld/weather.hpp"
#include "../../../mwrender/camera.hpp"
#include "../../../mwrender/renderingmanager.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        template <bool Resolved>
        int getLightingProfile(lua_State* lua)
        {
            const auto& base = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto p = Resolved ? base.resolved() : base;
            if (p.mExposure <= 0)
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_newtable(lua);
            const auto field = [&](const char* name, double value) {
                lua_pushnumber(lua, value);
                lua_setfield(lua, -2, name);
            };
            field("Exposure", p.mExposure);
            field("AmbientOcclusion", p.mAmbientOcclusion);
            field("ContactShadows", p.mContactShadows);
            field("ShadowSoftness", p.mShadowSoftness);
            field("SunScattering", p.mSunScattering);
            field("SkyLight", p.mSkyLight);
            field("Filmic", p.mFilmic);
            field("Contrast", p.mContrast);
            field("Saturation", p.mSaturation);
            field("Temperature", p.mTemperature);
            field("ShadowLift", p.mShadowLift);
            field("BounceLight", p.mBounceLight);
            field("SpecularResponse", p.mSpecularResponse);
            field("AerialPerspective", p.mAerialPerspective);
            field("HeightFog", p.mHeightFog);
            field("EmissiveBoost", p.mEmissiveBoost);
            field("Bloom", p.mBloom);
            field("BloomThreshold", p.mBloomThreshold);
            field("BloomRadius", p.mBloomRadius);
            field("OcclusionRadius", p.mOcclusionRadius);
            field("OcclusionSlices", p.mOcclusionSlices);
            field("ContactLength", p.mContactLength);
            field("ReflectionDetail", p.mReflectionDetail);
            field("WaterAbsorption", p.mWaterAbsorption);
            field("WaveStrength", p.mWaveStrength);
            field("ReflectionBlur", p.mReflectionBlur);
            field("EdgeSmoothing", p.mEdgeSmoothing);
            field("Sharpness", p.mSharpness);
            field("Underwater", p.mUnderwater);
            field("Penumbra", p.mPenumbra);
            field("TemporalAA", p.mTemporalAA);
            field("SunGlare", p.mSunGlare);
            field("LensFlare", p.mLensFlare);
            field("EyeAdaptation", p.mEyeAdaptation);
            field("AirScattering", p.mAirScattering);
            field("VolumetricFog", p.mVolumetricFog);
            field("SunShafts", p.mSunShafts);
            field("CloudShadows", p.mCloudShadows);
            field("CloudLighting", p.mCloudLighting);
            field("CloudCoverage", p.mCloudCoverage);
            field("CloudDensity", p.mCloudDensity);
            field("CloudAltitude", p.mCloudAltitude);
            field("LocalScattering", p.mLocalScattering);
            field("VolumeShadows", p.mVolumeShadows);
            field("Anisotropy", p.mAnisotropy);
            field("InteriorScattering", p.mInteriorScattering);
            field("GroundMist", p.mGroundMist);
            field("RiverMist", p.mRiverMist);
            field("MistHeight", p.mMistHeight);
            field("MistTurbulence", p.mMistTurbulence);
            field("MistDispersion", p.mMistDispersion);
            field("MistSpeed", p.mMistSpeed);
            field("MistCoverage", p.mMistCoverage);
            field("MoonShafts", p.mMoonShafts);
            field("UnderwaterShafts", p.mUnderwaterShafts);
            field("LightVolumes", p.mLightVolumes);
            field("InteriorReach", p.mInteriorReach);
            field("InteriorFill", p.mInteriorFill);
            field("InteriorFloor", p.mInteriorFloor);
            field("WorldBounce", p.mWorldBounce);
            field("BounceScattering", p.mBounceScattering);
            field("BounceQuality", p.mBounceQuality);
            field("LightRadiusScale", p.mLightRadiusScale);
            field("QuadraticAttenuation", p.mQuadraticAttenuation);
            field("FlickerMovement", p.mFlickerMovement);
            field("Spotlights", p.mSpotlights);
            field("SpotShadowCount", p.mSpotShadowCount);
            field("VolumeQuality", p.mVolumeQuality);
            field("CloudQuality", p.mCloudQuality);
            field("Wetness", p.mWetness);
            field("Puddles", p.mPuddles);
            field("MaterialResponse", p.mMaterialResponse);
            field("Parallax", p.mParallax);
            field("LeafTransmission", p.mLeafTransmission);
            field("WindResponse", p.mWindResponse);
            field("FoliageLight", p.mFoliageLight);
            field("Reflections", p.mReflections);
            field("ReflectionProbe", p.mReflectionProbe);
            field("IndirectLight", p.mIndirectLight);
            field("Irradiance", p.mIrradiance);
            field("TraceQuality", p.mTraceQuality);
            field("Twilight", p.mTwilight);
            field("TwilightWarmth", p.mTwilightWarmth);
            field("NightDarkness", p.mNightDarkness);
            field("Moonlight", p.mMoonlight);
            field("LocalLightBoost", p.mLocalLightBoost);
            field("ShaftContrast", p.mShaftContrast);
            field("CloudRim", p.mCloudRim);
            field("SplitTone", p.mSplitTone);
            field("AdaptationLimit", p.mAdaptationLimit);
            field("EnvironmentBlend", p.mEnvironmentBlend);
            return 1;
        }
        double lightingNumber(lua_State* lua, const char* name, bool optional, double minimum, double maximum,
            double fallback, int table = 2)
        {
            lua_getfield(lua, table, name);
            const double value = optional && lua_isnil(lua, -1) ? fallback : Math::number(lua, -1);
            lua_pop(lua, 1);
            if (!(value >= minimum && value <= maximum))
                throw std::invalid_argument(std::string("Invalid lighting field: ") + name);
            return value;
        }

        int setFoliagePatterns(lua_State* lua)
        {
            luaL_checktype(lua, 2, LUA_TTABLE);
            const int count = lua_objlen(lua, 2);
            if (count > 128)
                throw std::invalid_argument("Too many foliage texture patterns");
            std::vector<std::string> patterns;
            for (int i = 1; i <= count; ++i)
            {
                lua_rawgeti(lua, 2, i);
                const auto token = checkString(lua, -1);
                if (token.empty() || token.size() > 128)
                    throw std::invalid_argument("Expected a nonempty foliage texture substring of at most 128 bytes");
                patterns.emplace_back(token);
                lua_pop(lua, 1);
            }
            MWBase::Environment::get().getResourceSystem()->getImageManager()->setFoliagePatterns(std::move(patterns));
            return 0;
        }

        Render::LightOverride readLightOverride(lua_State* lua)
        {
            Render::LightOverride rule;
            lua_getfield(lua, -1, "Type");
            const auto type = checkString(lua, -1);
            if (type != "Spot" && type != "Point")
                throw std::invalid_argument("Light Type must be Spot or Point");
            const bool point = type == "Point";
            lua_pop(lua, 1);
            if (point)
                return rule;

            const auto vector = [lua](const char* name, bool optional) {
                lua_getfield(lua, -1, name);
                const auto value
                    = optional && lua_isnil(lua, -1) ? glm::vec3(0) : glm::vec3(Math::read<Math::Vector3>(lua, -1));
                lua_pop(lua, 1);
                if (!(glm::length(value) <= 65536.f))
                    throw std::invalid_argument("Invalid light override vector");
                return value;
            };
            const auto number = [lua](const char* name, double maximum, double fallback) {
                return static_cast<float>(lightingNumber(lua, name, true, 0, maximum, fallback, -1));
            };
            const float inner = number("InnerAngle", 89, 30);
            const float outer = number("OuterAngle", 89, 60);
            rule.mDirection = vector("Direction", false);
            if (!(glm::length(rule.mDirection) > 1e-6f && outer >= 1 && inner < outer))
                throw std::invalid_argument("Expected a nonzero spotlight direction and ordered cone half-angles");
            rule.mDirection = glm::normalize(rule.mDirection);
            rule.mInnerCos = std::cos(glm::radians(inner));
            rule.mOuterCos = std::cos(glm::radians(outer));
            if (rule.mInnerCos <= rule.mOuterCos)
                throw std::invalid_argument("Spotlight cone edges are too close");
            rule.mOffset = vector("Offset", true);
            rule.mIntensity = number("Intensity", 8, 1);
            rule.mSpill = number("AmbientSpill", 1, 0);
            lua_getfield(lua, -1, "CastShadows");
            rule.mCastShadows = !lua_isnil(lua, -1) && checkBoolean(lua, -1);
            lua_pop(lua, 1);
            return rule;
        }

        int setLightOverrides(lua_State* lua)
        {
            auto& target = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (lua_isnoneornil(lua, 2))
            {
                target.mLightOverrides.reset();
                return 0;
            }
            luaL_checktype(lua, 2, LUA_TTABLE);
            const int count = lua_objlen(lua, 2);
            if (count > 256)
                throw std::invalid_argument("Too many light overrides");
            auto rules = std::make_shared<Render::LightOverrides>();
            lua_pushnil(lua);
            while (lua_next(lua, 2))
            {
                luaL_checktype(lua, -2, LUA_TNUMBER);
                const double index = Math::number(lua, -2);
                if (!(index >= 1 && index <= count && index == std::floor(index)))
                    throw std::invalid_argument("Expected an array of light overrides");
                luaL_checktype(lua, -1, LUA_TTABLE);
                lua_getfield(lua, -1, "Model");
                lua_getfield(lua, -2, "RecordId");
                const bool model = !lua_isnil(lua, -2);
                const bool record = !lua_isnil(lua, -1);
                if (model == record)
                    throw std::invalid_argument("Expected exactly one of Model or RecordId");
                const auto key = model ? rules->modelKey(checkString(lua, -2)) : rules->recordKey(checkString(lua, -1));
                lua_pop(lua, 2);
                auto& entries = model ? rules->mModels : rules->mRecords;
                if (key.empty() || key.size() > 512 || !entries.emplace(key, readLightOverride(lua)).second)
                    throw std::invalid_argument("Invalid or duplicate light override key");
                lua_pop(lua, 1);
            }
            if (rules->mModels.size() + rules->mRecords.size() != static_cast<size_t>(count))
                throw std::invalid_argument("Expected a dense array of light overrides");
            target.mLightOverrides = std::move(rules);
            return 0;
        }

        int setMonochromeTint(lua_State* lua)
        {
            auto& profile = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (lua_isnoneornil(lua, 2))
                profile.mMonochromeTint.reset();
            else
            {
                const glm::vec3 tint(Math::read<Math::Vector3>(lua, 2));
                for (float channel : { tint.r, tint.g, tint.b })
                    if (!(channel >= 0 && channel <= 4))
                        throw std::invalid_argument("Expected monochrome tint channels between zero and four");
                profile.mMonochromeTint = tint;
            }
            return 0;
        }

        int setLightVolumes(lua_State* lua)
        {
            std::array<Render::LightVolume, Render::LightingProfile::maxVolumes> volumes{};
            unsigned count = 0;
            if (!lua_isnoneornil(lua, 2))
            {
                luaL_checktype(lua, 2, LUA_TTABLE);
                count = lua_objlen(lua, 2);
                if (count > volumes.size())
                    throw std::invalid_argument("Too many light volumes");
            }
            // Validate the entire replacement before changing the current scene.
            for (unsigned i = 0; i < count; ++i)
            {
                lua_rawgeti(lua, 2, i + 1);
                luaL_checktype(lua, -1, LUA_TTABLE);
                const auto vector = [lua](const char* name, float low, float high) {
                    lua_getfield(lua, -1, name);
                    const glm::vec3 value(Math::read<Math::Vector3>(lua, -1));
                    lua_pop(lua, 1);
                    for (int axis = 0; axis < 3; ++axis)
                        if (!(value[axis] >= low && value[axis] <= high))
                            throw std::invalid_argument("Light volume vector outside its range");
                    return value;
                };
                auto& volume = volumes[i];
                volume.mStart = vector("Start", -1e8f, 1e8f);
                volume.mEnd = vector("Finish", -1e8f, 1e8f);
                volume.mColor = vector("Color", 0.f, 1.f);
                lua_getfield(lua, -1, "Radius");
                volume.mRadius = static_cast<float>(Math::number(lua, -1));
                lua_pop(lua, 1);
                lua_getfield(lua, -1, "Density");
                volume.mDensity = static_cast<float>(Math::number(lua, -1));
                lua_pop(lua, 2);
                if (!(volume.mRadius >= 1 && volume.mRadius <= 65536 && volume.mDensity >= 0 && volume.mDensity <= 1))
                    throw std::invalid_argument("Invalid light volume radius or density");
            }
            auto& target = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            target.mVolumes = volumes;
            target.mVolumeCount = count;
            return 0;
        }

        int setLightingEnvironment(lua_State* lua)
        {
            Render::LightingEnvironment environment;
            if (!lua_isnoneornil(lua, 2))
            {
                luaL_checktype(lua, 2, LUA_TTABLE);
                const auto scale = [lua](const char* name) {
                    return static_cast<float>(lightingNumber(lua, name, true, .25, 4, 1));
                };
                const auto weight = [lua](const char* name) {
                    return static_cast<float>(lightingNumber(lua, name, true, 0, 1, 0));
                };
                environment.mTwilight = weight("Twilight");
                environment.mTwilightWarmth = weight("TwilightWarmth");
                environment.mNightDarkness = weight("NightDarkness");
                environment.mMoonlight = weight("Moonlight");
                environment.mLocalLightBoost = weight("LocalLightBoost");
                environment.mEmissiveBoost = scale("EmissiveBoost");
                environment.mBloomThreshold = scale("BloomThreshold");
                environment.mSunGlare = scale("SunGlare");
                environment.mVolumetricFog = scale("VolumetricFog");
                environment.mLocalScattering = scale("LocalScattering");
                environment.mGroundMist = scale("GroundMist");
                environment.mRiverMist = scale("RiverMist");
                environment.mMistHeight = scale("MistHeight");
                environment.mMistTurbulence = scale("MistTurbulence");
                environment.mMistDispersion = scale("MistDispersion");
                environment.mMistSpeed = scale("MistSpeed");
                environment.mMistCoverage = scale("MistCoverage");
                environment.mUnderwaterShafts = scale("UnderwaterShafts");
                environment.mSunShafts = scale("SunShafts");
                environment.mCloudCoverage = scale("CloudCoverage");
                environment.mCloudDensity = scale("CloudDensity");
                environment.mCloudShadows = scale("CloudShadows");
                environment.mSurfaceMoisture
                    = static_cast<float>(lightingNumber(lua, "SurfaceMoisture", true, 0, 1, 0));
                environment.mExposure = scale("Exposure");
                environment.mSaturation = scale("Saturation");
                environment.mTemperature = static_cast<float>(lightingNumber(lua, "Temperature", true, -1, 1, 0));
                environment.mSkyLight = scale("SkyLight");
                environment.mSunScattering = scale("SunScattering");
                environment.mHeightFog = scale("HeightFog");
                environment.mAerialPerspective = scale("AerialPerspective");
                environment.mBloom = scale("Bloom");
                environment.mWaveStrength = scale("WaveStrength");
                environment.mBounceLight = scale("BounceLight");
            }
            static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)))->mEnvironment = environment;
            return 0;
        }

        int setLightingProfile(lua_State* lua);
        int presentWeather(lua_State* lua);
        int supportsClusteredLighting(lua_State* state);
        int usesDistantTerrain(lua_State* state);
        int worldPointFromViewport(lua_State* lua);
        int viewportPointFromWorld(lua_State* lua);
    }

    void registerLightingService(lua_State* lua, Render::LightingProfile& profile)
    {
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &profile);
        setFunction<setLightingProfile>(lua, "SetProfile", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<getLightingProfile<false>>(lua, "GetProfile", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<getLightingProfile<true>>(lua, "GetResolvedProfile", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<setLightOverrides>(lua, "SetLightOverrides", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<setMonochromeTint>(lua, "SetMonochromeTint", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<setLightVolumes>(lua, "SetLightVolumes", 1);
        lua_pushlightuserdata(lua, &profile);
        setFunction<setLightingEnvironment>(lua, "SetEnvironment", 1);
        setFunction<setFoliagePatterns>(lua, "SetFoliagePatterns");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "LightingService");
    }

    void registerRenderService(lua_State* lua)
    {
        lua_newtable(lua);
        registerSceneModels(lua);
        setFunction<presentWeather>(lua, "PresentWeather");
        setFunction<supportsClusteredLighting>(lua, "SupportsClusteredLighting");
        setFunction<usesDistantTerrain>(lua, "UsesDistantTerrain");
        setFunction<worldPointFromViewport>(lua, "WorldPointFromViewport");
        setFunction<viewportPointFromWorld>(lua, "ViewportPointFromWorld");
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "RenderService");
    }

    namespace
    {
        int setLightingProfile(lua_State* lua)
        {
            Render::LightingProfile profile;
            if (!lua_isnoneornil(lua, 2))
            {
                luaL_checktype(lua, 2, LUA_TTABLE);
                const auto read = [lua](const char* name, bool optional = false, double minimum = 0, double maximum = 1,
                                      double fallback = 0) {
                    return static_cast<float>(lightingNumber(lua, name, optional, minimum, maximum, fallback));
                };
                profile.mExposure = read("Exposure", false, 0.01, 16);
                profile.mAmbientOcclusion = read("AmbientOcclusion");
                profile.mContactShadows = read("ContactShadows");
                profile.mShadowSoftness = read("ShadowSoftness");
                profile.mSunScattering = read("SunScattering", true);
                profile.mSkyLight = read("SkyLight", true);
                profile.mFilmic = read("Filmic", true);
                profile.mContrast = read("Contrast", true, 0.5, 1.5, 1);
                profile.mSaturation = read("Saturation", true, 0, 2, 1);
                profile.mTemperature = read("Temperature", true, -1, 1, 0);
                profile.mShadowLift = read("ShadowLift", true);
                profile.mBounceLight = read("BounceLight", true);
                profile.mSpecularResponse = read("SpecularResponse", true);
                profile.mAerialPerspective = read("AerialPerspective", true);
                profile.mHeightFog = read("HeightFog", true);
                profile.mEmissiveBoost = read("EmissiveBoost", true, 0, 4, 0);
                profile.mBloom = read("Bloom", true);
                profile.mBloomThreshold = read("BloomThreshold", true, 0, 4, 1);
                profile.mBloomRadius = read("BloomRadius", true, 0, 1, 0.5);
                const auto integer = [&](const char* name, int minimum, int maximum, int fallback) {
                    const double value = lightingNumber(lua, name, true, minimum, maximum, fallback);
                    if (static_cast<int>(value) != value)
                        throw std::invalid_argument(std::string("Expected integer lighting profile field: ") + name);
                    return static_cast<int>(value);
                };
                profile.mOcclusionRadius = read("OcclusionRadius", true, 0, 64, 0);
                profile.mOcclusionSlices = integer("OcclusionSlices", 2, 6, 3);
                profile.mContactLength = read("ContactLength", true, 0, 48, 0);
                profile.mReflectionDetail = integer("ReflectionDetail", -1, 4, -1);
                profile.mWaterAbsorption = read("WaterAbsorption", true);
                profile.mWaveStrength = read("WaveStrength", true, 0, 2, 1);
                profile.mReflectionBlur = read("ReflectionBlur", true);
                profile.mEdgeSmoothing = read("EdgeSmoothing", true);
                profile.mSharpness = read("Sharpness", true);
                profile.mUnderwater = read("Underwater", true);
                profile.mPenumbra = read("Penumbra", true);
                profile.mTemporalAA = read("TemporalAA", true);
                profile.mSunGlare = read("SunGlare", true);
                profile.mLensFlare = read("LensFlare", true);
                profile.mEyeAdaptation = read("EyeAdaptation", true);
                profile.mAirScattering = read("AirScattering", true);
                profile.mVolumetricFog = read("VolumetricFog", true);
                profile.mSunShafts = read("SunShafts", true);
                profile.mCloudShadows = read("CloudShadows", true);
                profile.mCloudLighting = read("CloudLighting", true);
                profile.mCloudCoverage = read("CloudCoverage", true);
                profile.mCloudDensity = read("CloudDensity", true);
                profile.mCloudAltitude = read("CloudAltitude", true, 2000, 64000, 12000);
                profile.mLocalScattering = read("LocalScattering", true);
                profile.mVolumeShadows = read("VolumeShadows", true);
                profile.mAnisotropy = read("Anisotropy", true);
                profile.mInteriorScattering = read("InteriorScattering", true);
                profile.mGroundMist = read("GroundMist", true);
                profile.mRiverMist = read("RiverMist", true);
                profile.mMistHeight = read("MistHeight", true, 0, 1, profile.mMistHeight);
                profile.mMistTurbulence = read("MistTurbulence", true, 0, 1, profile.mMistTurbulence);
                profile.mMistDispersion = read("MistDispersion", true, 0, 1, profile.mMistDispersion);
                profile.mMistSpeed = read("MistSpeed", true, 0, 1, profile.mMistSpeed);
                profile.mMistCoverage = read("MistCoverage", true, 0, 1, profile.mMistCoverage);
                profile.mMoonShafts = read("MoonShafts", true);
                profile.mUnderwaterShafts = read("UnderwaterShafts", true);
                profile.mLightVolumes = read("LightVolumes", true);
                profile.mInteriorReach = read("InteriorReach", true, 0.25, 3, 1);
                profile.mInteriorFill = read("InteriorFill", true, 0, 3, 1);
                profile.mInteriorFloor = read("InteriorFloor", true);
                profile.mWorldBounce = read("WorldBounce", true, 0, 3);
                profile.mBounceScattering = read("BounceScattering", true);
                profile.mBounceQuality = integer("BounceQuality", 0, 3, 0);
                profile.mLightRadiusScale = read("LightRadiusScale", true, 0, 100);
                if (profile.mLightRadiusScale > 0 && profile.mLightRadiusScale < 1)
                    throw std::invalid_argument("Expected LightRadiusScale to be zero or at least one");
                profile.mQuadraticAttenuation = read("QuadraticAttenuation", true, 0, 256);
                profile.mFlickerMovement = read("FlickerMovement", true, 0, 1024);
                profile.mSpotlights = read("Spotlights", true);
                profile.mSpotShadowCount = integer("SpotShadowCount", 0, 2, 0);
                profile.mVolumeQuality = integer("VolumeQuality", 0, 4, 0);
                profile.mCloudQuality = integer("CloudQuality", 0, 3, 0);
                profile.mWetness = read("Wetness", true);
                profile.mPuddles = read("Puddles", true);
                profile.mMaterialResponse = read("MaterialResponse", true);
                profile.mParallax = read("Parallax", true);
                profile.mLeafTransmission = read("LeafTransmission", true);
                profile.mWindResponse = read("WindResponse", true);
                profile.mFoliageLight = read("FoliageLight", true);
                profile.mReflections = read("Reflections", true);
                profile.mReflectionProbe = read("ReflectionProbe", true);
                profile.mIndirectLight = read("IndirectLight", true);
                profile.mIrradiance = read("Irradiance", true);
                profile.mTraceQuality = integer("TraceQuality", 0, 3, 0);
                profile.mTwilight = read("Twilight", true);
                profile.mTwilightWarmth = read("TwilightWarmth", true);
                profile.mNightDarkness = read("NightDarkness", true);
                profile.mMoonlight = read("Moonlight", true);
                profile.mLocalLightBoost = read("LocalLightBoost", true);
                profile.mShaftContrast = read("ShaftContrast", true);
                profile.mCloudRim = read("CloudRim", true);
                profile.mSplitTone = read("SplitTone", true);
                profile.mAdaptationLimit = read("AdaptationLimit", true, 1, 1.9, 1.9);
                profile.mEnvironmentBlend = read("EnvironmentBlend", true);
            }
            auto& target = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            profile.mLightOverrides = target.mLightOverrides;
            profile.mEnvironment = target.mEnvironment;
            profile.mMonochromeTint = target.mMonochromeTint;
            profile.mVolumes = target.mVolumes;
            profile.mVolumeCount = target.mVolumeCount;
            target = profile;
            return 0;
        }

        int presentWeather(lua_State* lua)
        {
            auto& store = MWBase::Environment::get().getWorld()->getAllWeather();
            luaL_checktype(lua, 2, LUA_TTABLE);
            const auto profile = [&](const char* name, bool optional = false) {
                lua_getfield(lua, 2, name);
                if (optional && lua_isnil(lua, -1))
                    return ESM::RefId{};
                const auto id = ESM::RefId::stringRefId(checkString(lua, -1));
                if (!store.search(id))
                    throw std::invalid_argument("Unknown weather profile");
                return id;
            };
            const auto direction = [&](const char* name) {
                lua_getfield(lua, 2, name);
                const auto& value = Math::read<Math::Vector3>(lua, -1);
                Misc::Vec3f vector(
                    static_cast<float>(value.x), static_cast<float>(value.y), static_cast<float>(value.z));
                if (!(vector.normalize() > 0.f) || !vector.valid())
                    throw std::invalid_argument("Expected a nonzero wind direction");
                return vector;
            };
            const auto amount = [&](const char* name, double maximum = 1.) {
                lua_getfield(lua, 2, name);
                return static_cast<float>(std::clamp<double>(Math::number(lua, -1), 0., maximum));
            };
            const auto next = profile("Next", true);
            lua_getfield(lua, 2, "UseNextEffects");
            const bool useNext = !next.empty() && checkBoolean(lua, -1);
            store.mPresentation = MWWorld::WeatherPresentation{ profile("Current"), next, amount("Blend"),
                direction("Wind"), direction("NextWind"), useNext, amount("Intensity"), amount("CloudBlend"),
                amount("Flash", 8.) };
            return 0;
        }

        int worldPointFromViewport(lua_State* lua)
        {
            const auto* camera = MWBase::Environment::get().getWorld()->getCamera();
            const double x = Math::number(lua, 2);
            const double y = Math::number(lua, 3);
            std::optional<double> depth;
            if (!lua_isnoneornil(lua, 4))
                depth = Math::number(lua, 4);
            if (camera)
            {
                const auto point = SceneUtil::worldPointFromViewport(
                    camera->getViewMatrix(), camera->getProjectionMatrix(), x, y, depth);
                if (point)
                    return Math::push(lua, Math::Vector3(point->x, point->y, point->z));
            }
            lua_pushnil(lua);
            return 1;
        }

        int viewportPointFromWorld(lua_State* lua)
        {
            const auto* camera = MWBase::Environment::get().getWorld()->getCamera();
            const auto& point = Math::read<Math::Vector3>(lua, 2);
            if (camera)
            {
                const auto pixel = SceneUtil::viewportPointFromWorld(
                    camera->getViewMatrix(), camera->getProjectionMatrix(), { point.x, point.y, point.z });
                if (pixel)
                    return Math::push(lua, Math::Vector2(pixel->x, pixel->y));
            }
            lua_pushnil(lua);
            return 1;
        }

        int supportsClusteredLighting(lua_State* state)
        {
            lua_pushboolean(state, true);
            return 1;
        }

        int usesDistantTerrain(lua_State* state)
        {
            const auto* renderer = MWBase::Environment::get().getWorld()->getRenderingManager();
            lua_pushboolean(state, renderer ? renderer->usesDistantTerrain() : Settings::terrain().mDistantTerrain.get());
            return 1;
        }
    }
}
