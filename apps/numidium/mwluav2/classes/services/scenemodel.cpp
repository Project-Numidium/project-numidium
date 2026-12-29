#include "renderservice.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include "../../../mwrender/effectmanager.hpp"
#include <components/sceneutil/placement.hpp>

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/soundmanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwrender/animation.hpp"
#include "../../../mwrender/renderingmanager.hpp"
#include "../../../mwrender/vismask.hpp"
#include "../../../mwsound/sound.hpp"

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char modelType[] = "Numidium.SceneModel";

        struct SceneModel
        {
            std::shared_ptr<MWRender::EffectModel> mVisual;
            std::vector<MWBase::Sound*> mSounds;
            ~SceneModel()
            {
                for (auto* sound : mSounds)
                    MWBase::Environment::get().getSoundManager()->stopSound(sound);
            }
        };

        using Handle = std::unique_ptr<SceneModel>;

        Handle& handle(lua_State* lua)
        {
            auto* value = static_cast<Handle*>(testUserdata(lua, 1, modelType));
            if (!value)
                throw std::invalid_argument("Expected a scene model");
            return *value;
        }

        SceneModel& model(lua_State* lua)
        {
            auto& value = handle(lua);
            if (!value)
                throw std::runtime_error("Scene model has been destroyed");
            return *value;
        }

        VFS::Path::Normalized mesh(lua_State* lua, int index)
        {
            auto path = VFS::Path::toNormalized(checkString(lua, index));
            if (path.value().empty())
                throw std::invalid_argument("Expected a model path");
            return path.value().starts_with("meshes/") ? path : Misc::ResourceHelpers::correctMeshPath(path);
        }

        Misc::Vec3f vector(lua_State* lua, int index, double limit = 1e8)
        {
            const auto point = Math::readPoint(lua, index, limit);
            return { point.mX, point.mY, point.mZ };
        }

        int create(lua_State* lua)
        {
            auto value = std::make_unique<SceneModel>();
            value->mVisual = MWBase::Environment::get().getWorld()->getRenderingManager()->createEffectModel(
                mesh(lua, 2), lua_isnoneornil(lua, 3) ? std::string_view{} : checkString(lua, 3), false);
            pushUserdata(lua, modelType, std::move(value));
            return 1;
        }

        int attach(lua_State* lua)
        {
            auto& value = model(lua);
            value.mVisual->attach(checkString(lua, 2), mesh(lua, 3));
            return 0;
        }

        int setPose(lua_State* lua)
        {
            auto& value = model(lua);
            const auto position = vector(lua, 2);
            auto direction = vector(lua, 3);
            const double age = Math::number(lua, 4);
            const double roll = lua_isnoneornil(lua, 5) ? 0 : Math::number(lua, 5);
            if (direction.normalize() > 0)
            {
                Misc::Rotation rotation;
                const Misc::Vec3f forward(0, 1, 0);
                rotation = Misc::Rotation::between(forward, direction);
                value.mVisual->mRoot->setAttitude(Misc::Rotation(roll, forward) * rotation);
            }
            value.mVisual->mRoot->setPosition(position);
            value.mVisual->sample(age, static_cast<float>(age));
            for (auto* sound : value.mSounds)
                sound->setPosition(position);
            return 0;
        }

        int setGlow(lua_State* lua)
        {
            auto& value = model(lua);
            value.mVisual->glow(Misc::Vec4f(vector(lua, 2, 1), 1.f));
            return 0;
        }

        int setLight(lua_State* lua)
        {
            auto& value = model(lua);
            const auto radius = std::clamp(Math::number(lua, 3), 0., 1e5);
            value.mVisual->light(Misc::Vec4f(vector(lua, 2, 1), 1.f), static_cast<float>(radius));
            return 0;
        }

        int loopSound(lua_State* lua)
        {
            auto& value = model(lua);
            const auto id = ESM::RefId::deserializeText(checkString(lua, 2));
            if (auto* sound = MWBase::Environment::get().getSoundManager()->playSound3D(
                    Misc::Vec3f(value.mVisual->mRoot->getPosition()), id, 1, 1, MWSound::Type::Sfx,
                    MWSound::PlayMode::Loop))
                value.mSounds.push_back(sound);
            return 0;
        }

        int destroy(lua_State* lua)
        {
            handle(lua).reset();
            return 0;
        }

        int ripple(lua_State* lua)
        {
            MWBase::Environment::get().getWorld()->getRenderingManager()->emitWaterRipple(vector(lua, 2));
            return 0;
        }

        int playEffectAt(lua_State* lua)
        {
            const auto texture = lua_isnoneornil(lua, 5) ? std::string_view{} : checkString(lua, 5);
            MWBase::Environment::get().getWorld()->getRenderingManager()->spawnEffect(
                mesh(lua, 2), texture, vector(lua, 3), static_cast<float>(std::clamp(Math::number(lua, 4), 0., 1e4)));
            return 0;
        }
    }

    void registerSceneModels(lua_State* lua)
    {
        if (luaL_newmetatable(lua, modelType))
        {
            lua_newtable(lua);
            setFunction<setPose>(lua, "SetPose");
            setFunction<attach>(lua, "Attach");
            setFunction<setGlow>(lua, "SetGlow");
            setFunction<setLight>(lua, "SetLight");
            setFunction<loopSound>(lua, "LoopSound");
            setFunction<destroy>(lua, "Destroy");
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, "__index");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
        setFunction<create>(lua, "CreateModel");
        setFunction<ripple>(lua, "EmitWaterRipple");
        setFunction<playEffectAt>(lua, "PlayEffectAt");
    }
}
