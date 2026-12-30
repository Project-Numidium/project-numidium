#include "renderservice.hpp"
#include <components/misc/vector.hpp>

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/sceneutil/viewportprojection.hpp>
#include <components/render/lighting.hpp>
#include <components/resource/resourcesystem.hpp>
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
        int getLightingProfile(lua_State* lua)
        {
            const auto& p = *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1)));
            if (p.mExposure <= 0)
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_newtable(lua);
            const auto field = [&](const char* name, float value) {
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
            return 1;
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
        setFunction<getLightingProfile>(lua, "GetProfile", 1);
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
                const auto read = [&](const char* name, bool optional = false, double minimum = 0, double maximum = 1,
                                      double fallback = 0) {
                    lua_getfield(lua, 2, name);
                    const double value = optional && lua_isnil(lua, -1) ? fallback : Math::number(lua, -1);
                    lua_pop(lua, 1);
                    if (!(value >= minimum && value <= maximum))
                        throw std::invalid_argument(std::string("Invalid lighting profile field: ") + name);
                    return static_cast<float>(value);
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
            }
            *static_cast<Render::LightingProfile*>(lua_touserdata(lua, lua_upvalueindex(1))) = profile;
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
