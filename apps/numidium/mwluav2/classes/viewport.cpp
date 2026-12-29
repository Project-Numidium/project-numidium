#include "viewport.hpp"
#include "../bindingcontext.hpp"
#include "../inventoryadapter.hpp"
#include <components/misc/vector.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/world.hpp"
#include "../../mwworld/inventorystore.hpp"
#include "../../mwrender/renderingmanager.hpp"
#include <MyGUI_ITexture.h>
#include <components/lua/sharedvalues.hpp>

#include <algorithm>
#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    namespace
    {
        constexpr char type[] = "LuaV2.Viewport";
        constexpr char cameraType[] = "LuaV2.ViewportCamera";
        using Handle = std::shared_ptr<Viewport>;

        int indexView(lua_State* lua);
        int assignView(lua_State* lua);
        int indexCamera(lua_State* lua);
        int assignCamera(lua_State* lua);
        int destroy(lua_State* lua);
        int resize(lua_State* lua);
        int refresh(lua_State* lua);
        int pick(lua_State* lua);
    }

    void registerViewport(lua_State* lua)
    {
        if (luaL_newmetatable(lua, type))
        {
            setFunction<indexView>(lua, "__index");
            setFunction<assignView>(lua, "__newindex");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
        if (luaL_newmetatable(lua, cameraType))
        {
            setFunction<indexCamera>(lua, "__index");
            setFunction<assignCamera>(lua, "__newindex");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
    }

    void pushViewport(lua_State* lua, const Handle& viewport)
    {
        pushUserdata(lua, type, viewport);
    }

    Viewport::Viewport()
    {
        mSize = { 512, 512 };
        mNodes.emplace_back(std::make_shared<SceneNode>())->mName = "Root";
    }

    void Viewport::destroy()
    {
        mDestroyed = true;
        mTexture.reset();
        mScene.reset();
        mNodes.clear();
        mPlayer = nullptr;
        mSize = { 0, 0 };
    }

    void Viewport::tick(double dt)
    {
        if (mAnimated)
        {
            mTime += dt;
            mAdvance = true;
        }
    }

    void Viewport::resize(int width, int height)
    {
        if (width < 1 || height < 1 || width > 2048 || height > 2048)
            throw std::invalid_argument("Expected viewport dimensions between 1 and 2048");
        if (mSize.width == width && mSize.height == height)
            return;
        mScene.reset();
        mSize = { width, height };
        invalidate();
    }

    void Viewport::prepare()
    {
        if (mDestroyed || (!mDirty && !mAdvance))
            return;

        auto& world = *MWBase::Environment::get().getWorld();
        if (!mScene)
        {
            auto scene = world.getRenderingManager()->createPreviewScene(
                mSize.width, mSize.height, mPlayer ? world.getPlayerPtr() : MWWorld::Ptr{});
            scene->root().addChild(mNodes.front()->mTransform);
            auto texture = scene->makeGuiTexture();
            if (mPlayer)
            {
                auto& actor = static_cast<MWRender::InventoryPreview&>(*scene);
                actor.rebuild();
                actor.attachTo(mPlayer->mTransform);
                mRefreshActor = true;
            }
            mTexture = std::move(texture);
            mScene = std::move(scene);
        }
        if (mPlayer && std::exchange(mRefreshActor, false))
        {
            auto& actor = static_cast<MWRender::InventoryPreview&>(*mScene);
            actor.updatePtr(world.getPlayerPtr());
            actor.update(mHiddenSlots);
        }
        for (const auto& node : mNodes)
            if (node->mBindings)
            {
                node->mBindings->finishPose(mTime, static_cast<float>(mTime));
                node->mTransform->setStaticModel(node->mBindings->presentation(), true);
            }
        world.getRenderingManager()->updatePreview(*mScene, mView, mTime);
        mDirty = false;
        mAdvance = false;
    }

    namespace
    {
        Handle& self(lua_State* lua, const char* name = type)
        {
            auto& view = handle<Handle>(lua, 1, name);
            if (view->mDestroyed)
                throw std::runtime_error("Viewport has been destroyed");
            return view;
        }

        int destroy(lua_State* lua)
        {
            handle<Handle>(lua, 1, type)->destroy();
            return 0;
        }

        int resize(lua_State* lua)
        {
            self(lua)->resize(checkInteger<int>(lua, 2), checkInteger<int>(lua, 3));
            return 0;
        }

        int refresh(lua_State* lua)
        {
            auto& view = *self(lua);
            unsigned hidden = 0;
            if (!lua_isnoneornil(lua, 2))
            {
                luaL_checktype(lua, 2, LUA_TTABLE);
                for (int i = 1; i <= lua_objlen(lua, 2); ++i)
                {
                    lua_rawgeti(lua, 2, i);
                    const auto name = checkString(lua, -1);
                    for (int slot = 0; slot < MWWorld::InventoryStore::Slots; ++slot)
                        if (equipmentSlotName(slot) == name)
                            hidden |= 1u << slot;
                    lua_pop(lua, 1);
                }
            }
            view.mHiddenSlots = hidden;
            view.mRefreshActor = true;
            view.invalidate();
            return 0;
        }

        int pick(lua_State* lua)
        {
            auto& view = self(lua);
            double x = checkNumber(lua, 2);
            double y = checkNumber(lua, 3);
            if (!view->mScene || view->mDirty || !(x >= 0 && x <= 1 && y >= 0 && y <= 1))
                return 0;
            const auto hit = view->mScene->pick(2 * x - 1, 1 - 2 * y);
            if (!hit)
                return 0;
            lua_newtable(lua);
            pushVector(lua, hit->mPosition);
            lua_setfield(lua, -2, "Position");
            pushVector(lua, hit->mNormal);
            lua_setfield(lua, -2, "Normal");
            for (auto it = hit->mPath.rbegin(); it != hit->mPath.rend(); ++it)
            {
                const auto node
                    = std::ranges::find_if(view->mNodes, [&](const auto& n) { return n->mTransform.get() == *it; });
                if (node == view->mNodes.end())
                    continue;
                pushNode(lua, view, node->get());
                lua_setfield(lua, -2, "Node");
                if (node->get() == view->mPlayer)
                {
                    const auto& preview = static_cast<const MWRender::InventoryPreview&>(*view->mScene);
                    const auto slot = equipmentSlotName(preview.slotForHit(*hit));
                    if (!slot.empty())
                    {
                        pushString(lua, slot);
                        lua_setfield(lua, -2, "EquipmentSlot");
                    }
                }
                break;
            }
            lua_setreadonly(lua, -1, true);
            return 1;
        }

        void pushColor(lua_State* lua, Misc::Vec4f color)
        {
            color.a() = 1;
            LuaUtil::pushMathValue(lua, Misc::Color::fromVec(color));
        }

        int indexView(lua_State* lua)
        {
            const auto key = checkString(lua, 2);
            if (key == "Destroy")
            {
                pushFunction<destroy>(lua);
                return 1;
            }
            auto& view = self(lua);
            const auto& settings = view->mView;
            if (key == "Texture")
                pushUserdata(lua, imageResourceType, ImageResource{ nullptr, {}, true, view });
            else if (key == "Root")
                pushNode(lua, view, view->mNodes.front().get());
            else if (key == "Camera")
                pushUserdata(lua, cameraType, view);
            else if (key == "Width")
                lua_pushinteger(lua, view->mSize.width);
            else if (key == "Height")
                lua_pushinteger(lua, view->mSize.height);
            else if (key == "Animated")
                lua_pushboolean(lua, view->mAnimated);
            else if (key == "LightDirection")
                pushVector(lua, settings.mDirection);
            else if (key == "LightColor")
                pushColor(lua, settings.mDiffuse);
            else if (key == "AmbientColor")
                pushColor(lua, settings.mAmbient);
            else if (key == "BackgroundColor")
                pushColor(lua, settings.mBackground);
            else if (key == "BackgroundTransparency")
                lua_pushnumber(lua, 1 - settings.mBackground.a());
            else if (key == "Resize")
                pushFunction<resize>(lua);
            else if (key == "Refresh")
                pushFunction<refresh>(lua);
            else if (key == "Pick")
                pushFunction<pick>(lua);
            else
                throw std::invalid_argument("Unknown viewport property");
            return 1;
        }

        int assignView(lua_State* lua)
        {
            auto& view = *self(lua);
            auto& settings = view.mView;
            const auto key = checkString(lua, 2);
            if (key == "Animated")
                view.mAnimated = checkBoolean(lua, 3);
            else if (key == "LightDirection")
            {
                auto direction = readVector(lua, 3);
                if (direction.normalize() == 0)
                    throw std::invalid_argument("Expected a light direction");
                settings.mDirection = direction;
            }
            else if (key == "BackgroundTransparency")
            {
                const double value = checkNumber(lua, 3);
                if (!(value >= 0 && value <= 1))
                    throw std::invalid_argument("Expected transparency between 0 and 1");
                settings.mBackground.a() = static_cast<float>(1 - value);
            }
            else
            {
                auto color = LuaUtil::readMathValue<Misc::Color>(lua, 3);
                if (!color)
                    throw std::invalid_argument("Expected a Color");
                if (key == "LightColor")
                    settings.mDiffuse = color->toVec();
                else if (key == "AmbientColor")
                    settings.mAmbient = color->toVec();
                else if (key == "BackgroundColor")
                {
                    const float alpha = settings.mBackground.a();
                    settings.mBackground = color->toVec();
                    settings.mBackground.a() = alpha;
                }
                else
                    throw std::invalid_argument("Unknown or read-only viewport property");
            }
            view.invalidate();
            return 0;
        }

        int indexCamera(lua_State* lua)
        {
            const auto& camera = self(lua, cameraType)->mView;
            const auto key = checkString(lua, 2);
            if (key == "Position")
                pushVector(lua, camera.mPosition);
            else if (key == "Target")
                pushVector(lua, camera.mTarget);
            else if (key == "Up")
                pushVector(lua, camera.mUp);
            else if (key == "Orthographic")
                lua_pushboolean(lua, camera.mOrthographic);
            else if (key == "OrthographicHeight")
                lua_pushnumber(lua, camera.mOrthoHeight);
            else if (key == "FieldOfView")
                lua_pushnumber(lua, camera.mFov);
            else if (key == "NearPlane")
                lua_pushnumber(lua, camera.mNear);
            else if (key == "FarPlane")
                lua_pushnumber(lua, camera.mFar);
            else
                throw std::invalid_argument("Unknown viewport camera property");
            return 1;
        }

        int assignCamera(lua_State* lua)
        {
            auto& view = *self(lua, cameraType);
            auto camera = view.mView;
            const auto key = checkString(lua, 2);
            if (key == "Position")
                camera.mPosition = readVector(lua, 3);
            else if (key == "Target")
                camera.mTarget = readVector(lua, 3);
            else if (key == "Up")
                camera.mUp = readVector(lua, 3);
            else if (key == "Orthographic")
                camera.mOrthographic = checkBoolean(lua, 3);
            else if (key == "OrthographicHeight")
                camera.mOrthoHeight = static_cast<float>(checkNumber(lua, 3));
            else if (key == "FieldOfView")
                camera.mFov = static_cast<float>(checkNumber(lua, 3));
            else if (key == "NearPlane")
                camera.mNear = static_cast<float>(checkNumber(lua, 3));
            else if (key == "FarPlane")
                camera.mFar = static_cast<float>(checkNumber(lua, 3));
            else
                throw std::invalid_argument("Unknown viewport camera property");
            if (!(camera.mNear > 0 && camera.mNear < camera.mFar && camera.mFar <= 1e8f && camera.mFov > 0
                    && camera.mFov < 180 && camera.mOrthoHeight > 0 && camera.mOrthoHeight <= 1e8f
                    && ((camera.mTarget - camera.mPosition) ^ camera.mUp).length2() > 1e-10f))
                throw std::invalid_argument("Invalid viewport projection or camera orientation");
            view.mView = camera;
            view.invalidate();
            return 0;
        }
    }
}
