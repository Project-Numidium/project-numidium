#ifndef NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP
#define NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP

#include <components/luav2/signal.hpp>

#include <optional>
#include <osg/Vec2f>

namespace LuaV2
{
    class CameraService
    {
    public:
        void registerService(lua_State* lua, bool nativeCamera);
        osg::Vec2f look(osg::Vec2f delta, osg::Vec2f gyro);

    private:
        static int rotate(lua_State* lua);
        RuntimeSignal mLookInput;
        bool mSampling = false;
        std::optional<osg::Vec2f> mAngles;
    };
}

#endif
