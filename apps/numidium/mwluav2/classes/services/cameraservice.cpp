#include "cameraservice.hpp"
#include "../camera.hpp"
#include <components/luav2/datatypes/math.hpp>
#include <components/misc/vector.hpp>

#include <components/settings/values.hpp>

#include <glm/geometric.hpp>

#include <cmath>
#include <memory>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char previewKey[] = "Numidium.Camera.ActorPreview";
    }

    void CameraService::clearPreview(lua_State* lua)
    {
        lua_pushnil(lua);
        lua_rawsetfield(lua, LUA_REGISTRYINDEX, previewKey);
    }

    const ActorPreview* CameraService::preview(lua_State* lua)
    {
        lua_rawgetfield(lua, LUA_REGISTRYINDEX, previewKey);
        const auto* result = static_cast<ActorPreview*>(lua_touserdata(lua, -1));
        lua_pop(lua, 1);
        return result;
    }

    int CameraService::setPreview(lua_State* lua)
    {
        if (lua_isnoneornil(lua, 2))
        {
            clearPreview(lua);
            return 0;
        }
        if (!lua_istable(lua, 2))
            throw std::invalid_argument("Expected actor presentation attributes");
        ActorPreview preview{};
        preview.mRight = checkNumber(lua, 3);
        preview.mForward = checkNumber(lua, 4);
        preview.mHeight = checkNumber(lua, 5);
        preview.mYaw = checkNumber(lua, 6);
        if (!lua_isnoneornil(lua, 8))
            preview.mOrbit = checkNumber(lua, 8);
        if (!lua_isnoneornil(lua, 7))
        {
            luaL_checktype(lua, 7, LUA_TTABLE);
            auto& light = preview.mLight.emplace();
            lua_getfield(lua, 7, "Offset");
            light.mOffset = glm::vec3(Math::read<Math::Vector3>(lua, -1));
            lua_getfield(lua, 7, "Color");
            light.mColor = glm::vec3(Math::read<Math::Vector3>(lua, -1));
            lua_getfield(lua, 7, "Radius");
            light.mRadius = static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 3);
            if (!(glm::length(light.mOffset) <= 10000 && light.mRadius > 0 && light.mRadius <= 10000))
                throw std::invalid_argument("Invalid preview light transform");
            for (float channel : { light.mColor.r, light.mColor.g, light.mColor.b })
                if (!(channel >= 0 && channel <= 16))
                    throw std::invalid_argument("Expected preview light channels between zero and 16");
        }
        for (const auto n : { preview.mRight, preview.mForward, preview.mHeight, preview.mYaw, preview.mOrbit })
            if (!std::isfinite(n) || std::abs(n) > 10000)
                throw std::invalid_argument("Invalid preview transform");
        lua_pushnil(lua);
        while (lua_next(lua, 2))
        {
            if (lua_type(lua, -2) != LUA_TSTRING)
                throw std::invalid_argument("Expected a string preview attribute name");
            const std::string key(checkString(lua, -2));
            if (key.size() > 64 || preview.mAttributes.size() >= 64)
                throw std::invalid_argument("Invalid preview attribute");
            auto& value = preview.mAttributes[key];
            if (lua_isboolean(lua, -1))
                value = checkBoolean(lua, -1);
            else if (lua_type(lua, -1) == LUA_TNUMBER && std::isfinite(checkNumber(lua, -1)))
                value = checkNumber(lua, -1);
            else if (lua_type(lua, -1) == LUA_TSTRING && checkString(lua, -1).size() <= 512)
                value = std::string(checkString(lua, -1));
            else
                throw std::invalid_argument("Expected a scalar preview attribute");
            lua_pop(lua, 1);
        }
        auto* storage = lua_newuserdatadtor(lua, sizeof(ActorPreview),
            [](lua_State*, void* value) { std::destroy_at(static_cast<ActorPreview*>(value)); });
        std::construct_at(static_cast<ActorPreview*>(storage), std::move(preview));
        lua_rawsetfield(lua, LUA_REGISTRYINDEX, previewKey);
        return 0;
    }

    void CameraService::registerService(lua_State* lua, bool nativeCamera)
    {
        lua_newtable(lua);
        if (nativeCamera)
        {
            pushCurrentCamera(lua);
            lua_setfield(lua, -2, "CurrentCamera");
        }
        lua_pushlightuserdata(lua, this);
        setFunction<getSceneYaw>(lua, "GetSceneYaw", 1);
        if (!nativeCamera)
        {
            lua_pushlightuserdata(lua, this);
            setFunction<setFocus>(lua, "SetSceneFocus", 1);
        }
        setFunction<setPreview>(lua, "SetActorPreview");
        mLookInput.push(lua);
        lua_setfield(lua, -2, "LookInput");
        lua_pushlightuserdata(lua, this);
        setFunction<rotate>(lua, "Rotate", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "CameraService");
    }

    int CameraService::setFocus(lua_State* lua)
    {
        auto& service = *static_cast<CameraService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        if (lua_isnoneornil(lua, 2))
        {
            service.clearFocus();
            return 0;
        }
        const auto id = checkString(lua, 2);
        const double height = checkNumber(lua, 3);
        const double distance = checkNumber(lua, 4);
        if (id.empty() || id.size() > 256 || !std::isfinite(height) || std::abs(height) > 10000
            || !(distance >= 1 && distance <= 10000))
            throw std::invalid_argument("Invalid scene focus");
        const float duration = lua_isnoneornil(lua, 5) ? 0.f : static_cast<float>(checkNumber(lua, 5));
        std::optional<float> fov;
        if (!lua_isnoneornil(lua, 6))
            fov = static_cast<float>(checkNumber(lua, 6));
        if (!(duration >= 0 && std::isfinite(duration)) || (fov && !(*fov > 0 && *fov < 180)))
            throw std::invalid_argument("Invalid focus duration or field of view");
        service.mFocus = SceneFocus{ std::string(id), height, distance, duration, fov };
        return 0;
    }

    int CameraService::getSceneYaw(lua_State* lua)
    {
        const auto& service = *static_cast<CameraService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        if (service.mSceneYaw)
            lua_pushnumber(lua, *service.mSceneYaw);
        else
            lua_pushnil(lua);
        return 1;
    }

    int CameraService::rotate(lua_State* lua)
    {
        auto& service = *static_cast<CameraService*>(lua_touserdata(lua, lua_upvalueindex(1)));
        if (!service.mSampling || service.mAngles)
            throw std::runtime_error("Rotate is available once per LookInput event");
        const auto yaw = static_cast<float>(checkNumber(lua, 2));
        const auto pitch = static_cast<float>(checkNumber(lua, 3));
        if (!std::isfinite(yaw) || !std::isfinite(pitch))
            throw std::invalid_argument("Expected finite camera angles");
        service.mAngles.emplace(yaw, pitch);
        return 0;
    }

    Misc::Vec2f CameraService::look(Misc::Vec2f delta, Misc::Vec2f gyro)
    {
        mAngles.reset();
        mSampling = true;
        mLookInput.emit([&](lua_State* lua) {
            lua_createtable(lua, 0, 4);
            lua_pushnumber(lua, delta.x());
            lua_setfield(lua, -2, "X");
            lua_pushnumber(lua, delta.y());
            lua_setfield(lua, -2, "Y");
            lua_pushnumber(lua, gyro.x());
            lua_setfield(lua, -2, "GyroYaw");
            lua_pushnumber(lua, gyro.y());
            lua_setfield(lua, -2, "GyroPitch");
            lua_setreadonly(lua, -1, true);
        });
        mSampling = false;
        if (mAngles)
            return *mAngles;

        // Content without an application camera controller retains native look sensitivity.
        const auto& input = Settings::input();
        const float scale = input.mCameraSensitivity / 256.f;
        return gyro
            + Misc::Vec2f(delta.x() * (input.mInvertXAxis ? -scale : scale),
                delta.y() * (input.mInvertYAxis ? -scale : scale) * input.mCameraYMultiplier);
    }
}
