#include "effectmanager.hpp"

#include <osg/PositionAttitudeTransform>

#include <components/misc/resourcehelpers.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>

#include <components/sceneutil/controller.hpp>

#include "animation.hpp"
#include "util.hpp"
#include "vismask.hpp"

#include <algorithm>

namespace MWRender
{

    EffectManager::EffectManager(osg::ref_ptr<osg::Group> parent, Resource::ResourceSystem* resourceSystem)
        : mParentNode(std::move(parent))
        , mResourceSystem(resourceSystem)
    {
    }

    EffectManager::~EffectManager()
    {
        clear();
    }

    void EffectManager::addEffect(VFS::Path::NormalizedView model, std::string_view textureOverride,
        const osg::Vec3f& worldPosition, float scale, bool isMagicVFX, bool useAmbientLight, std::string_view effectId,
        bool loop)
    {
        Effect effect;
        effect.mAnimTime = std::make_shared<EffectAnimationTime>();
        effect.mLoop = loop;
        effect.mEffectId = effectId;

        if (auto source = mResourceSystem->getSceneManager()->getSceneModel(model))
        {
            auto instance = source->instantiate();
            Render::TexturePtr texture;
            if (!textureOverride.empty())
                texture = mResourceSystem->getImageManager()->getImage(Misc::ResourceHelpers::correctTexturePath(
                    VFS::Path::Normalized(textureOverride), *mResourceSystem->getVFS()));
            instance->configureEffect(texture, isMagicVFX, useAmbientLight);
            effect.mMaxControllerLength = instance->mDuration;
            effect.mBindings = std::make_shared<SceneUtil::ActorBindings>(instance);
            effect.mPose = std::make_shared<AnimationPose>(*effect.mBindings);
            effect.mPose->update(0., glm::vec3(0));
            osg::ref_ptr<SceneUtil::PositionAttitudeTransform> placement = new SceneUtil::PositionAttitudeTransform;
            placement->setPosition(worldPosition);
            placement->setScale({ scale, scale, scale });
            placement->setNodeMask(Mask_Effect);
            placement->setStaticModel(instance, true);
            effect.mTransform = placement;
            mParentNode->addChild(placement);
            mEffects.push_back(std::move(effect));
            return;
        }
    }

    void EffectManager::removeEffect(std::string_view effectId)
    {
        mEffects.erase(std::remove_if(mEffects.begin(), mEffects.end(),
                           [effectId, this](Effect& effect) {
                               if (effectId == effect.mEffectId)
                               {
                                   mParentNode->removeChild(effect.mTransform);
                                   return true;
                               }

                               return false;
                           }),
            mEffects.end());
    }

    void EffectManager::update(float dt)
    {
        mEffects.erase(std::remove_if(mEffects.begin(), mEffects.end(),
                           [dt, this](Effect& effect) {
                               bool remove = false;
                               effect.mAnimTime->addTime(dt);
                               if (effect.mAnimTime->getTime() >= effect.mMaxControllerLength)
                               {
                                   if (effect.mLoop)
                                   {
                                       float remainder = effect.mAnimTime->getTime() - effect.mMaxControllerLength;
                                       effect.mAnimTime->resetTime(remainder);
                                   }
                                   else
                                   {
                                       mParentNode->removeChild(effect.mTransform);
                                       remove = true;
                                   }
                               }

                               if (!remove && effect.mPose)
                               {
                                   effect.mTime += dt;
                                   effect.mPose->update(effect.mTime, glm::vec3(0), effect.mAnimTime->getTime());
                                   effect.mBindings->model()->updateBounds();
                                   effect.mTransform->dirtyBound();
                               }
                               return remove;
                           }),
            mEffects.end());
    }

    void EffectManager::appendRoots(std::vector<osg::Group*>& roots) const
    {
        for (const auto& effect : mEffects)
            roots.push_back(effect.mTransform.get());
    }

    void EffectManager::clear()
    {
        for (const auto& effect : mEffects)
        {
            mParentNode->removeChild(effect.mTransform);
        }
        mEffects.clear();
    }

}
