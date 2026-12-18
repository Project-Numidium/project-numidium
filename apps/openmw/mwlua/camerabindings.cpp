#include "camerabindings.hpp"

#include "nearbybindings.hpp"

#include <components/lua/binding.hpp>
#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/misc/convert.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/raycasting.hpp"
#include "../mwrender/camera.hpp"
#include "../mwrender/renderingmanager.hpp"

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        using CameraMode = MWRender::Camera::Mode;

        MWBase::World& world()
        {
            return *MWBase::Environment::get().getWorld();
        }
        MWRender::Camera* camera()
        {
            return world().getCamera();
        }
        MWRender::RenderingManager* renderingManager()
        {
            return world().getRenderingManager();
        }

        float checkFiniteFloat(lua_State* lua, int index)
        {
            const auto value = static_cast<float>(checkNumber(lua, index));
            if (!std::isfinite(value))
                throw std::invalid_argument("Value must be finite");
            return value;
        }

        template <class T>
        T checkVector(lua_State* lua, int index)
        {
            if (auto value = LuaUtil::readMathValue<T>(lua, index))
                return *value;
            throw std::runtime_error("Expected a vector");
        }

        template <class T>
        int pushResult(lua_State* lua, const T& result)
        {
            if constexpr (std::is_arithmetic_v<T>)
                lua_pushnumber(lua, static_cast<lua_Number>(result));
            else
                LuaUtil::pushMathValue(lua, result);
            return 1;
        }
    }

    void pushCameraPackage(lua_State* lua)
    {
        lua_newtable(lua);
        lua_createtable(lua, 0, 5);
        const auto mode = [lua](const char* key, CameraMode value) {
            lua_pushinteger(lua, static_cast<int>(value));
            lua_setfield(lua, -2, key);
        };
        mode("Static", CameraMode::Static);
        mode("FirstPerson", CameraMode::FirstPerson);
        mode("ThirdPerson", CameraMode::ThirdPerson);
        mode("Vanity", CameraMode::Vanity);
        mode("Preview", CameraMode::Preview);
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "MODE");

        // Bridge the existing Camera interface and version-0 save payload to the CLIENT controller.
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, camera()->controller().mBaseDistance);
        }>(lua, "_baseDistance");
        setFunction<+[](lua_State* state) -> int {
            camera()->controller().mBaseDistance = std::max(0.f, checkFiniteFloat(state, 1));
            return 0;
        }>(lua, "_setBaseDistance");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, camera()->controller().mTargetDistance);
        }>(lua, "_targetDistance");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, static_cast<int>(camera()->controller().mPrimary));
        }>(lua, "_primaryMode");
        setFunction<+[](lua_State* state) -> int {
            auto& controller = camera()->controller();
            controller.mModeEnabled = checkBoolean(state, 1);
            controller.mPreviewEnabled = checkBoolean(state, 2);
            controller.mZoomEnabled = checkBoolean(state, 3);
            controller.mOffsetEnabled = checkBoolean(state, 4);
            controller.mBobbingEnabled = checkBoolean(state, 5);
            return 0;
        }>(lua, "_setOverrides");

        setFunction<+[](lua_State* state) -> int { return pushResult(state, static_cast<int>(camera()->getMode())); }>(
            lua, "getMode");
        setFunction<+[](lua_State* state) -> int {
            if (const auto mode = camera()->getQueuedMode())
                lua_pushinteger(state, static_cast<int>(*mode));
            else
                lua_pushnil(state);
            return 1;
        }>(lua, "getQueuedMode");
        setFunction<+[](lua_State* state) -> int {
            const auto mode = static_cast<CameraMode>(checkInteger(state, 1));
            camera()->setMode(mode, !lua_isnoneornil(state, 2) && checkBoolean(state, 2));
            return 0;
        }>(lua, "setMode");

        setFunction<+[](lua_State* state) -> int {
            const auto v = checkBoolean(state, 1);
            camera()->allowCharacterDeferredRotation(v);
            return 0;
        }>(lua, "allowCharacterDeferredRotation");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkBoolean(state, 1);
            camera()->showCrosshair(v);
            return 0;
        }>(lua, "showCrosshair");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Misc::Convert::toGlm(camera()->getTrackedPosition()));
        }>(lua, "getTrackedPosition");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Misc::Convert::toGlm(camera()->getPosition()));
        }>(lua, "getPosition");

        // All angles are negated in order to make camera rotation consistent with objects rotation.
        // TODO: Fix the inconsistency of rotation direction in camera.cpp.
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getPitch()); }>(lua, "getPitch");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getYaw()); }>(lua, "getYaw");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getRoll()); }>(lua, "getRoll");

        setFunction<+[](lua_State* state) -> int {
            const auto pos = checkVector<glm::vec3>(state, 1);
            camera()->setStaticPosition(Misc::Convert::toOsg(pos));
            return 0;
        }>(lua, "setStaticPosition");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setPitch(-v, true);
            if (camera()->getMode() == CameraMode::ThirdPerson)
                camera()->calculateDeferredRotation();
            return 0;
        }>(lua, "setPitch");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setYaw(-v, true);
            if (camera()->getMode() == CameraMode::ThirdPerson)
                camera()->calculateDeferredRotation();
            return 0;
        }>(lua, "setYaw");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setRoll(-v);
            return 0;
        }>(lua, "setRoll");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setExtraPitch(-v);
            return 0;
        }>(lua, "setExtraPitch");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setExtraYaw(-v);
            return 0;
        }>(lua, "setExtraYaw");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setExtraRoll(-v);
            return 0;
        }>(lua, "setExtraRoll");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkVector<glm::vec2>(state, 1);
            renderingManager()->setProjectionOffset(Misc::Convert::toOsg(v));
            return 0;
        }>(lua, "setProjectionOffset");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getExtraPitch()); }>(
            lua, "getExtraPitch");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getExtraYaw()); }>(
            lua, "getExtraYaw");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, -camera()->getExtraRoll()); }>(
            lua, "getExtraRoll");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Misc::Convert::toGlm(renderingManager()->getProjectionOffset()));
        }>(lua, "getProjectionOffset");

        setFunction<+[](lua_State* state) -> int { return pushResult(state, camera()->getCameraDistance()); }>(
            lua, "getThirdPersonDistance");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setPreferredCameraDistance(v);
            return 0;
        }>(lua, "setPreferredThirdPersonDistance");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Misc::Convert::toGlm(camera()->getFirstPersonOffset()));
        }>(lua, "getFirstPersonOffset");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkVector<glm::vec3>(state, 1);
            camera()->setFirstPersonOffset(Misc::Convert::toOsg(v));
            return 0;
        }>(lua, "setFirstPersonOffset");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Misc::Convert::toGlm(camera()->getFocalPointTargetOffset()));
        }>(lua, "getFocalPreferredOffset");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkVector<glm::vec2>(state, 1);
            camera()->setFocalPointTargetOffset(Misc::Convert::toOsg(v));
            return 0;
        }>(lua, "setFocalPreferredOffset");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, camera()->getFocalPointTransitionSpeed());
        }>(lua, "getFocalTransitionSpeed");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            camera()->setFocalPointTransitionSpeed(v);
            return 0;
        }>(lua, "setFocalTransitionSpeed");
        setFunction<+[](lua_State*) -> int {
            camera()->instantTransition();
            return 0;
        }>(lua, "instantTransition");

        setFunction<+[](lua_State* state) -> int { return pushResult(state, camera()->getCollisionType()); }>(
            lua, "getCollisionType");
        setFunction<+[](lua_State* state) -> int {
            const auto collisionType = checkInteger(state, 1);
            camera()->setCollisionType(collisionType);
            return 0;
        }>(lua, "setCollisionType");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, osg::DegreesToRadians(Settings::camera().mFieldOfView));
        }>(lua, "getBaseFieldOfView");
        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, osg::DegreesToRadians(renderingManager()->getFieldOfView()));
        }>(lua, "getFieldOfView");
        setFunction<+[](lua_State* state) -> int {
            const auto v = checkFiniteFloat(state, 1);
            renderingManager()->setFieldOfView(osg::RadiansToDegrees(v));
            return 0;
        }>(lua, "setFieldOfView");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, Settings::camera().mViewingDistance.get());
        }>(lua, "getBaseViewDistance");
        setFunction<+[](lua_State* state) -> int { return pushResult(state, renderingManager()->getViewDistance()); }>(
            lua, "getViewDistance");
        setFunction<+[](lua_State* state) -> int {
            const auto d = checkFiniteFloat(state, 1);
            renderingManager()->setViewDistance(d, true);
            return 0;
        }>(lua, "setViewDistance");

        setFunction<+[](lua_State* state) -> int {
            return pushResult(state, LuaUtil::asTransform(Misc::Convert::toGlm(camera()->getViewMatrix())));
        }>(lua, "getViewTransform");

        // Both viewport<->world helpers keep their math in osg (row-vector) and only convert
        // when crossing the Lua boundary.
        setFunction<+[](lua_State* state) -> int {
            const auto pos = checkVector<glm::vec2>(state, 1);
            const double width = Settings::video().mResolutionX;
            const double height = Settings::video().mResolutionY;
            double aspect = (height == 0.0) ? 1.0 : width / height;
            double fovTan = std::tan(osg::DegreesToRadians(renderingManager()->getFieldOfView()) / 2);
            osg::Matrixf invertedViewMatrix;
            invertedViewMatrix.invert(camera()->getViewMatrix());
            float x = static_cast<float>((pos.x * 2 - 1) * aspect * fovTan);
            float y = static_cast<float>((1 - pos.y * 2) * fovTan);
            return pushResult(state,
                Misc::Convert::toGlm(invertedViewMatrix.preMult(osg::Vec3f(x, y, -1)) - camera()->getPosition()));
        }>(lua, "viewportToWorldVector");

        setFunction<+[](lua_State* state) -> int {
            const auto posIn = checkVector<glm::vec3>(state, 1);
            const int width = Settings::video().mResolutionX;
            const int height = Settings::video().mResolutionY;

            const osg::Vec3f pos = Misc::Convert::toOsg(posIn);
            osg::Matrix windowMatrix
                = osg::Matrix::translate(1.0, 1.0, 1.0) * osg::Matrix::scale(0.5 * width, 0.5 * height, 0.5);
            osg::Vec3f vpCoords = pos * (camera()->getViewMatrix() * camera()->getProjectionMatrix() * windowMatrix);

            // Move 0,0 to top left to match viewportToWorldVector
            vpCoords.y() = height - vpCoords.y();

            // Set the z component to be distance from camera, in world space units
            vpCoords.z() = (pos - camera()->getPosition()).length();

            return pushResult(state, Misc::Convert::toGlm(vpCoords));
        }>(lua, "worldToViewportVector");

        setFunction<+[](lua_State* state) -> int {
            pushRayResult(state, world().getFocusRay());
            return 1;
        }>(lua, "getFocusRay");

        LuaUtil::wrapReadOnly(lua);
    }

}
