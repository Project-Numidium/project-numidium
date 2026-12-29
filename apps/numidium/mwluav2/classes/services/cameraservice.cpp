#include "cameraservice.hpp"
#include "../camera.hpp"
#include <components/misc/vector.hpp>

#include <components/settings/values.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    void CameraService::registerService(lua_State* lua, bool nativeCamera)
    {
        lua_newtable(lua);
        if (nativeCamera)
        {
            pushCurrentCamera(lua);
            lua_setfield(lua, -2, "CurrentCamera");
        }
        mLookInput.push(lua);
        lua_setfield(lua, -2, "LookInput");
        lua_pushlightuserdata(lua, this);
        setFunction<rotate>(lua, "Rotate", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "CameraService");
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
