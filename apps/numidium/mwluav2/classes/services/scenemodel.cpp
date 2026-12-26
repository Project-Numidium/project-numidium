#include "renderservice.hpp"

#include <osg/PositionAttitudeTransform>

#include <components/lua/binding.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/controller.hpp>
#include <components/sceneutil/lightmanager.hpp>
#include <components/sceneutil/util.hpp>
#include <components/sceneutil/visitor.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/soundmanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwrender/animation.hpp"
#include "../../../mwrender/renderingmanager.hpp"
#include "../../../mwrender/util.hpp"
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
            osg::ref_ptr<osg::PositionAttitudeTransform> mRoot = new osg::PositionAttitudeTransform;
            std::shared_ptr<MWRender::EffectAnimationTime> mTime = std::make_shared<MWRender::EffectAnimationTime>();
            std::vector<MWBase::Sound*> mSounds;
            osg::ref_ptr<SceneUtil::LightSource> mLight;

            ~SceneModel()
            {
                for (auto* sound : mSounds)
                    MWBase::Environment::get().getSoundManager()->stopSound(sound);
                if (mRoot->getNumParents())
                    mRoot->getParent(0)->removeChild(mRoot);
            }

            void add(osg::Group* parent, VFS::Path::NormalizedView path, std::string_view texture)
            {
                auto resources = MWBase::Environment::get().getResourceSystem();
                auto instance = resources->getSceneManager()->getInstance(path, parent);
                SceneUtil::AssignControllerSourcesVisitor assign(mTime);
                instance->accept(assign);
                if (!texture.empty())
                    MWRender::overrideFirstRootTexture(VFS::Path::toNormalized(texture), resources, *instance);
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

        osg::Vec3f vector(lua_State* lua, int index, double limit = 1e8)
        {
            const auto point = Math::readPoint(lua, index, limit);
            return { point.mX, point.mY, point.mZ };
        }

        int create(lua_State* lua)
        {
            auto value = std::make_unique<SceneModel>();
            value->mRoot->setNodeMask(MWRender::Mask_Effect);
            value->mRoot->addCullCallback(new SceneUtil::LightListCallback);
            value->add(value->mRoot, mesh(lua, 2), lua_isnoneornil(lua, 3) ? std::string_view{} : checkString(lua, 3));
            MWBase::Environment::get().getWorld()->getRenderingManager()->getLightRoot()->addChild(value->mRoot);
            pushUserdata(lua, modelType, std::move(value));
            return 1;
        }

        int attach(lua_State* lua)
        {
            auto& value = model(lua);
            SceneUtil::FindByNameVisitor find(std::string(checkString(lua, 2)));
            value.mRoot->accept(find);
            if (find.mFoundNode)
                value.add(find.mFoundNode, mesh(lua, 3), {});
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
                osg::Quat rotation;
                const osg::Vec3f forward(0, 1, 0);
                rotation.makeRotate(forward, direction);
                value.mRoot->setAttitude(osg::Quat(roll, forward) * rotation);
            }
            value.mRoot->setPosition(position);
            value.mTime->resetTime(static_cast<float>(age));
            for (auto* sound : value.mSounds)
                sound->setPosition(position);
            return 0;
        }

        int setGlow(lua_State* lua)
        {
            auto& value = model(lua);
            SceneUtil::addEnchantedGlow(
                value.mRoot, MWBase::Environment::get().getResourceSystem(), osg::Vec4f(vector(lua, 2, 1), 1.f));
            return 0;
        }

        int setLight(lua_State* lua)
        {
            auto& value = model(lua);
            SceneUtil::Light light;
            light.setAmbient(osg::Vec4(1, 1, 1, 1));
            light.setDiffuse(osg::Vec4(vector(lua, 2, 1), 1));
            light.setSpecular(osg::Vec4(0, 0, 0, 0));
            light.setConstantAttenuation(0.f);
            light.setLinearAttenuation(0.1f);
            light.setQuadraticAttenuation(0.f);
            light.setPosition(osg::Vec4f(osg::Vec3f(value.mRoot->getPosition()), 1.f));
            const auto radius = std::clamp(Math::number(lua, 3), 0., 1e5);
            if (!value.mLight)
            {
                value.mLight = new SceneUtil::LightSource;
                value.mLight->setNodeMask(MWRender::Mask_Lighting);
                value.mRoot->addChild(value.mLight);
            }
            value.mLight->setRadius(static_cast<float>(radius));
            value.mLight->setLight(light);
            return 0;
        }

        int loopSound(lua_State* lua)
        {
            auto& value = model(lua);
            const auto id = ESM::RefId::deserializeText(checkString(lua, 2));
            if (auto* sound = MWBase::Environment::get().getSoundManager()->playSound3D(
                    osg::Vec3f(value.mRoot->getPosition()), id, 1, 1, MWSound::Type::Sfx, MWSound::PlayMode::Loop))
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
