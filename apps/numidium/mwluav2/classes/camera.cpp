#include "camera.hpp"
#include <components/misc/vector.hpp>
#include <glm/trigonometric.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/world.hpp"
#include "../../mwphysics/raycasting.hpp"
#include "../../mwrender/renderingmanager.hpp"
#include "../enums/enums.hpp"

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/settings/values.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        constexpr char cameraType[] = "LuaV2.Camera";
        int readProperty(lua_State* lua);
        int writeProperty(lua_State* lua);
        int instantTransition(lua_State* lua);
        int setMode(lua_State* lua);
        int showCrosshair(lua_State* lua);
        int setCollision(lua_State* lua);
    }

    void pushCurrentCamera(lua_State* lua)
    {
        if (luaL_newmetatable(lua, cameraType))
        {
            setFunction<readProperty>(lua, "__index");
            setFunction<writeProperty>(lua, "__newindex");
            setFunction<instantTransition>(lua, "InstantTransition");
            setFunction<setMode>(lua, "SetMode");
            setFunction<showCrosshair>(lua, "ShowCrosshair");
            setFunction<setCollision>(lua, "SetCollision");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
        pushUserdata(lua, cameraType, true);
    }

    namespace
    {
        MWRender::Camera& current(lua_State* lua)
        {
            if (!testUserdata(lua, 1, cameraType))
                throw std::invalid_argument("Expected Camera");
            return *MWBase::Environment::get().getWorld()->getCamera();
        }

        int readProperty(lua_State* lua)
        {
            auto& camera = current(lua);
            const auto key = checkString(lua, 2);
            const auto& controller = camera.controller();
            if (key == "Mode")
                pushCameraMode(lua, camera.getMode());
            else if (key == "QueuedMode" && camera.getQueuedMode())
                pushCameraMode(lua, *camera.getQueuedMode());
            else if (key == "PrimaryMode")
                pushCameraMode(lua, controller.mPrimary);
            else if (key == "BaseDistance")
                lua_pushnumber(lua, controller.mBaseDistance);
            else if (key == "TargetDistance")
                lua_pushnumber(lua, controller.mTargetDistance);
            else if (key == "PreferredDistance")
                lua_pushnumber(lua, camera.getPreferredCameraDistance());
            else if (key == "Distance")
                lua_pushnumber(lua, camera.getCameraDistance());
            else if (key == "Yaw")
                lua_pushnumber(lua, -camera.getYaw());
            else if (key == "Pitch")
                lua_pushnumber(lua, -camera.getPitch());
            else if (key == "Roll")
                lua_pushnumber(lua, -camera.getRoll());
            else if (key == "ExtraRoll")
                lua_pushnumber(lua, -camera.getExtraRoll());
            else if (key == "FirstPersonHeight")
                lua_pushnumber(lua, camera.getFirstPersonOffset().z());
            else if (key == "FocalOffset")
            {
                const auto offset = camera.getFocalPointTargetOffset();
                Math::push(lua, Math::Vector2(offset.x(), offset.y()));
            }
            else if (key == "TransitionSpeed")
                lua_pushnumber(lua, camera.getFocalPointTransitionSpeed());
            else if (key == "Position" || key == "TrackedPosition")
            {
                const Misc::Vec3d position = key == "Position" ? camera.getPosition() : camera.getTrackedPosition();
                Math::push(lua, Math::Vector3(position.x(), position.y(), position.z()));
            }
            else if (key == "Rotation" || key == "Transform")
            {
                const auto q = camera.getOrient();
                const Math::Quaternion rotation(q.w(), q.x(), q.y(), q.z());
                if (key == "Rotation")
                    return Math::push(lua, rotation);
                const auto& p = camera.getPosition();
                return Math::push(lua, Math::Transform{ { p.x(), p.y(), p.z() }, rotation });
            }
            else if (key == "FieldOfView")
                lua_pushnumber(
                    lua, glm::radians(MWBase::Environment::get().getWorld()->getRenderingManager()->getFieldOfView()));
            else if (key == "BaseFieldOfView")
                lua_pushnumber(lua, glm::radians(Settings::camera().mFieldOfView.get()));
            else if (key == "ModeEnabled")
                lua_pushboolean(lua, controller.mModeEnabled);
            else if (key == "ZoomEnabled")
                lua_pushboolean(lua, controller.mZoomEnabled);
            else if (key == "PreviewEnabled")
                lua_pushboolean(lua, controller.mPreviewEnabled);
            else if (key == "OffsetEnabled")
                lua_pushboolean(lua, controller.mOffsetEnabled);
            else if (key == "BobbingEnabled")
                lua_pushboolean(lua, controller.mBobbingEnabled);
            else
            {
                if (key.starts_with("__"))
                    lua_pushnil(lua);
                else
                {
                    luaL_getmetatable(lua, cameraType);
                    lua_rawgetfield(lua, -1, std::string(key).c_str());
                }
            }
            return 1;
        }

        float finiteNumber(lua_State* lua, int index)
        {
            const auto value = static_cast<float>(checkNumber(lua, index));
            if (!std::isfinite(value))
                throw std::invalid_argument("Camera properties must be finite");
            return value;
        }

        int writeProperty(lua_State* lua)
        {
            auto& camera = current(lua);
            const auto key = checkString(lua, 2);
            if (key == "Mode")
            {
                camera.setMode(readCameraMode(lua, 3), false);
                return 0;
            }
            if (key == "PrimaryMode")
                camera.controller().mPrimary = readCameraMode(lua, 3);
            else if (key == "FocalOffset")
            {
                const auto& offset = Math::read<Math::Vector2>(lua, 3);
                const float x = static_cast<float>(offset.x);
                const float y = static_cast<float>(offset.y);
                if (!std::isfinite(x) || !std::isfinite(y))
                    throw std::invalid_argument("Invalid focal offset");
                camera.setFocalPointTargetOffset({ x, y });
            }
            else
            {
                const float value = finiteNumber(lua, 3);
                if (key == "BaseDistance" && value >= 0)
                    camera.controller().mBaseDistance = value;
                else if (key == "TargetDistance" && value >= 0)
                    camera.controller().mTargetDistance = value;
                else if (key == "PreferredDistance" && value >= 0)
                    camera.setPreferredCameraDistance(value);
                else if (key == "TransitionSpeed" && value >= 0)
                    camera.setFocalPointTransitionSpeed(value);
                else if (key == "Yaw")
                    camera.setYaw(-value, true);
                else if (key == "Pitch")
                    camera.setPitch(-value, true);
                else if (key == "Roll")
                    camera.setRoll(-value);
                else if (key == "ExtraRoll")
                    camera.setExtraRoll(-value);
                else if (key == "FirstPersonHeight")
                    camera.setFirstPersonOffset({ 0, 0, value });
                else if (key == "FieldOfView" && value > 0 && value < std::numbers::pi)
                    MWBase::Environment::get().getWorld()->getRenderingManager()->setFieldOfView(glm::degrees(value));
                else
                    throw std::invalid_argument("Invalid camera property or value");
            }
            return 0;
        }

        int instantTransition(lua_State* lua)
        {
            current(lua).instantTransition();
            return 0;
        }

        int setMode(lua_State* lua)
        {
            current(lua).setMode(readCameraMode(lua, 2), !lua_isnoneornil(lua, 3) && checkBoolean(lua, 3));
            return 0;
        }

        int showCrosshair(lua_State* lua)
        {
            current(lua).showCrosshair(checkBoolean(lua, 2));
            return 0;
        }

        int setCollision(lua_State* lua)
        {
            int mask = (MWPhysics::CollisionType_Default & ~MWPhysics::CollisionType_Actor)
                | MWPhysics::CollisionType_CameraOnly;
            if (checkBoolean(lua, 2))
                mask |= MWPhysics::CollisionType_VisualOnly;
            current(lua).setCollisionType(mask);
            current(lua).allowCharacterDeferredRotation(checkBoolean(lua, 3));
            return 0;
        }
    }
}
