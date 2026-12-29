#ifndef NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP
#define NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP

#include <components/luav2/signal.hpp>
#include <components/misc/vector.hpp>

#include <optional>

namespace LuaV2
{
    class CameraService
    {
    public:
        void registerService(lua_State* lua, bool nativeCamera);
        Misc::Vec2f look(Misc::Vec2f delta, Misc::Vec2f gyro);

    private:
        static int rotate(lua_State* lua);
        RuntimeSignal mLookInput;
        bool mSampling = false;
        std::optional<Misc::Vec2f> mAngles;
    };
}

#endif
