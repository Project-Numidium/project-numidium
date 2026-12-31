#ifndef NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP
#define NUMIDIUM_MWLUAV2_CAMERASERVICE_HPP

#include <components/luav2/interaction.hpp>
#include <components/luav2/signal.hpp>
#include <components/misc/vector.hpp>

#include <glm/vec3.hpp>

#include <optional>
#include <string>

namespace LuaV2
{
    struct PreviewLight
    {
        glm::vec3 mOffset;
        glm::vec3 mColor;
        float mRadius;
    };

    struct ActorPreview
    {
        Attributes mAttributes;
        double mRight, mForward, mHeight, mYaw, mOrbit;
        std::optional<PreviewLight> mLight;
    };

    struct SceneFocus
    {
        std::string mActor;
        double mHeight;
        double mDistance;
        float mDuration;
        std::optional<float> mVerticalFov;
    };

    class CameraService
    {
    public:
        void setSceneYaw(std::optional<float> yaw) { mSceneYaw = yaw; }
        const std::optional<SceneFocus>& focus() const { return mFocus; }
        void clearFocus() { mFocus.reset(); }
        static const ActorPreview* preview(lua_State* lua);
        static void clearPreview(lua_State* lua);
        void registerService(lua_State* lua, bool nativeCamera);
        Misc::Vec2f look(Misc::Vec2f delta, Misc::Vec2f gyro);

    private:
        std::optional<SceneFocus> mFocus;
        static int setFocus(lua_State* lua);
        static int setPreview(lua_State* lua);
        std::optional<float> mSceneYaw;
        static int getSceneYaw(lua_State* lua);
        static int rotate(lua_State* lua);
        RuntimeSignal mLookInput;
        bool mSampling = false;
        std::optional<Misc::Vec2f> mAngles;
    };
}

#endif
